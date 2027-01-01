"""
QueryExecutor class for handling SPARQL query execution.

This module provides the QueryExecutor class that handles query execution
and result processing for different SPARQL query types.

Copyright (C) 2025, David Beckett https://www.dajobe.org/

This package is Free Software and part of Redland http://librdf.org/

It is licensed under the following three licenses as alternatives:
   1. GNU Lesser General Public License (LGPL) V2.1 or any newer version
   2. GNU General Public License (GPL) V2 or any newer version
   3. Apache License, V2.0 or any newer version

You may not use this file except in compliance with at least one of
the above three licenses.

See LICENSE.html or LICENSE.txt at the top of this package for the
complete terms and further detail along with the license texts for
the licenses in COPYING.LIB, COPYING and LICENSE-2.0.txt respectively.
"""

import csv
import io
import json
import logging
import xml.etree.ElementTree as ET
import re
from pathlib import Path
from typing import List, Optional, Dict, Any, Tuple
from urllib.parse import unquote, urljoin, urlsplit

from ..config import TestConfig
from ..test_types import (
    EXIT_FAILURE, EXIT_SUCCESS, ROQET_EXIT_WARNINGS, SYNTAX_TEST_TYPES, TestType,
)
from .rdf_results import RDF_FORMATS, json_boolean, rdf_rows, triples, xml_boolean
from ..utils import QueryExecutionError, run_command, find_tool


# The parts of a query in which a word is not a keyword, and then words.
# The longest match wins for an IRI, as in the SPARQL grammar.
_QUERY_TOKEN = re.compile(
    r"""
      (?P<iri><[^<>"{}|^`\\\x00-\x20]*>)
    | \#[^\r\n]*                                       # comment
    | \"\"\"(?:[^"\\]|\\.|"(?!""))*\"\"\"               # strings
    | '''(?:[^'\\]|\\.|'(?!''))*'''
    | "(?:[^"\\\r\n]|\\.)*"
    | '(?:[^'\\\r\n]|\\.)*'
    | [?$@][\w-]+                                      # variable or language
    | (?P<name>(?:\w[\w.\-\u0080-\U0010ffff]*)?:       # prefixed name
         (?:[\w.:\-\u0080-\U0010ffff]|%[0-9A-Fa-f]{2}|\\.)*)
    | (?P<word>\w+)
    """,
    re.VERBOSE | re.DOTALL,
)


def query_words(query_content: str) -> List[str]:
    """List the keywords, function names and numbers of a query in upper case."""
    return [
        match["word"].upper()
        for match in _QUERY_TOKEN.finditer(query_content)
        if match["word"]
    ]


def dataset_graphs(query_content: str, base: str) -> List[str]:
    """List the IRIs of FROM and FROM NAMED.

    Args:
        query_content: The query
        base: The URI of the query, for the relative IRIs in it
    """
    prefixes: Dict[str, str] = {}
    graphs = []
    before = ["", ""]
    for match in _QUERY_TOKEN.finditer(query_content):
        kind, token = match.lastgroup, match[0]
        if kind is None:
            continue
        words = [word.upper() for word in before]
        if kind == "iri":
            iri = urljoin(base, token[1:-1])
            # urljoin() omits an empty fragment, which is usual in a prefix
            if token.endswith("#>") and not iri.endswith("#"):
                iri += "#"
            if words[1] == "BASE":
                base = iri
            elif words[0] == "PREFIX":
                prefixes[before[1]] = iri
        elif kind == "name":
            prefix, colon, local = token.partition(":")
            iri = prefixes.get(prefix + colon, "") + re.sub(r"\\(.)", r"\1", local)
        if kind != "word" and (words[1] == "FROM" or words == ["FROM", "NAMED"]):
            graphs.append(iri)
        before = [before[1], token]
    return graphs


def is_file_uri(uri: str) -> bool:
    """Check whether a URI is that of a whole file, which roqet can read."""
    parts = urlsplit(uri)
    return parts.scheme == "file" and not parts.fragment


# What roqet prints when it refuses a query, which has the query inside.
# This is its last message, so look for the last end.
_PARSING_FAILED = re.compile(
    r"^\S+: Parsing query '.*'(?: \([0-9]+ bytes\))? failed$",
    re.MULTILINE | re.DOTALL,
)


class QueryType:
    """Represents the type of SPARQL query."""

    def __init__(self, query_content: str):
        words = query_words(query_content)
        # Only BASE and PREFIX can come before the word that gives the form.
        form = next((word for word in words if word not in ("BASE", "PREFIX")), None)
        self.is_construct = form == "CONSTRUCT"
        self.is_ask = form == "ASK"
        self.is_select = form == "SELECT"
        self.is_describe = form == "DESCRIBE"
        # FROM is not a keyword anywhere else in a query
        self.has_dataset = "FROM" in words


class UnsupportedTestError(QueryExecutionError):
    """Raised when roqet has no way to run a test."""


class QueryFailedError(QueryExecutionError):
    """Raised when roqet ran and reported that the query failed.

    This is the only error that can be an expected failure.
    """


class AbnormalExitError(QueryExecutionError):
    """Raised when a test could not run, or roqet crashed or timed out.

    Such a test has no result, so it can never be an expected failure.
    """


class QueryResult:
    """Represents the result of a SPARQL query execution."""

    def __init__(
        self,
        content: str,
        result_type: str,
        count: int = 0,
        vars_order: Optional[List[str]] = None,
        boolean_value: Optional[bool] = None,
        format: str = "text",
        metadata: Optional[Dict[str, Any]] = None,
    ):
        self.content = content
        self.result_type = result_type  # "graph", "bindings", "boolean"
        self.count = count
        self.vars_order = vars_order or []
        self.boolean_value = boolean_value
        self.format = format
        self.metadata = metadata or {}


class QueryExecutor:
    """Handles query execution and result processing for different SPARQL query types."""

    def __init__(self):
        self.logger = logging.getLogger(__name__)
        self.roqet_path = None

    def _ensure_roqet_available(self) -> str:
        """Ensure roqet is available and return its path."""
        if not self.roqet_path:
            self.roqet_path = find_tool("roqet")
            if not self.roqet_path:
                raise RuntimeError("Could not find 'roqet' command")
        return self.roqet_path

    def detect_query_type(self, config: TestConfig) -> QueryType:
        """Detect the type of SPARQL query from the query content."""
        try:
            # First try to get query from direct attribute (for tests)
            query_content = getattr(config, "query", None)
            if query_content is None:
                # Fall back to reading from file
                query_content = config.test_file.read_text()
        except (AttributeError, FileNotFoundError):
            # Fallback for test configs that might not have test_file or file issues
            query_content = ""
        return QueryType(query_content)

    def _run_roqet(self, config: TestConfig, args: List[str]) -> Tuple[int, str, str]:
        """Run roqet and return its status, output and errors.

        The status is that of a success, a warning or a failure. Anything else
        raises an error, as does a file that is missing or cannot be read, for
        which roqet has the same status as for a bad query.
        """
        for path in [config.test_file, *config.data_files, *config.named_data_files]:
            if str(path) not in args:
                continue  # A query with FROM does not use the data files
            if not path.is_file():
                raise AbnormalExitError(f"Missing test file {path}")
            try:
                path.open("rb").close()
            except OSError as e:
                raise AbnormalExitError(f"Cannot read test file {path}: {e.strerror}")

        self.logger.debug(f"Running: {' '.join(args)}")
        returncode, stdout, stderr = run_command(cmd=args, cwd=str(Path.cwd()))

        # The sanitizers can exit with the same status as a failed query.
        sanitizer = re.search(
            r"ERROR: \w+Sanitizer|runtime error:", _PARSING_FAILED.sub("", stderr)
        )
        if sanitizer or returncode not in (
            EXIT_SUCCESS, EXIT_FAILURE, ROQET_EXIT_WARNINGS
        ):
            raise AbnormalExitError(
                f"roqet stopped abnormally with exit code {returncode}: {stderr}"
            )
        return returncode, stdout, stderr

    def check_syntax(self, config: TestConfig) -> Tuple[bool, str]:
        """Parse the query without running it.

        Returns:
            Tuple of (whether roqet accepts the query, its error messages)

        Raises:
            AbnormalExitError: If roqet failed before it could parse the query
        """
        args = [
            self._ensure_roqet_available(), "-q", "-n", "-W", "0", str(config.test_file)
        ]
        returncode, _, stderr = self._run_roqet(config, args)
        # roqet has the same status for every error. Only the parser says this.
        if returncode == EXIT_FAILURE and not _PARSING_FAILED.search(stderr):
            raise AbnormalExitError(f"roqet did not parse the query: {stderr}")
        return returncode != EXIT_FAILURE, stderr

    def build_roqet_args(
        self, config: TestConfig, query_type: QueryType, result_format: str = None
    ) -> List[str]:
        """Build roqet command line arguments for the given test configuration."""
        args = [self._ensure_roqet_available(), "-q", str(config.test_file)]

        # Check if this is a syntax test by looking at the actual test type
        # Don't guess based on test name - use the manifest test type
        test_type = getattr(config, "test_type", "")
        is_syntax_test = False

        if test_type:
            # Check if this is actually a syntax test type from the manifest
            is_syntax_test = test_type in SYNTAX_TEST_TYPES

        if is_syntax_test:
            # For actual syntax tests, only parse, don't execute
            args.extend(["-n", "-W", "0"])
        else:
            # Add data files for regular tests. A query with FROM or FROM NAMED
            # chooses from the available graphs, so do not add them all.
            if not query_type.has_dataset:
                for data_file in config.data_files:
                    args.extend(["-D", str(data_file)])
                for graph_file in config.named_data_files:
                    args.extend(["-G", str(graph_file)])

            # Add result format - use provided format or default based on query type
            if result_format:
                args.extend(["-r", result_format])
            # Leave graph queries at roqet's N-Triples default. Turtle can
            # abbreviate typed literals and change their lexical forms.
            elif not (query_type.is_construct or query_type.is_describe):
                if query_type.is_select:
                    args.extend(["-r", "csv"])
                elif query_type.is_ask:
                    args.extend(["-r", "srj"])

        return args

    def execute_construct_query(self, config: TestConfig) -> QueryResult:
        """Execute a CONSTRUCT or DESCRIBE query and return the result."""
        query_type = self.detect_query_type(config)
        if not (query_type.is_construct or query_type.is_describe):
            raise ValueError("Query is not a CONSTRUCT or DESCRIBE query")

        args = self.build_roqet_args(config, query_type)
        returncode, stdout, stderr = self._run_roqet(config, args)

        if returncode == EXIT_FAILURE:
            raise QueryFailedError(
                f"roqet failed with exit code {returncode}: {stderr}"
            )

        triple_count = len(triples(stdout))

        # Add metadata about warnings and exit code
        metadata = {
            "exit_code": returncode,
            "warnings_generated": returncode == ROQET_EXIT_WARNINGS,
            "stderr": stderr,
        }

        return QueryResult(
            content=stdout,
            result_type="graph",
            count=triple_count,
            format="ntriples",
            metadata=metadata,
        )

    def execute_ask_query(self, config: TestConfig) -> QueryResult:
        """Execute an ASK query and return the result."""
        query_type = self.detect_query_type(config)
        if not query_type.is_ask:
            raise ValueError("Query is not an ASK query")

        # Every build can write XML, but SRJ needs YAJL. Use it only to test it.
        srj = bool(config.result_file) and config.result_file.suffix == ".srj"
        result_format = "srj" if srj else "xml"
        args = self.build_roqet_args(config, query_type, result_format)
        returncode, stdout, stderr = self._run_roqet(config, args)

        if returncode == EXIT_FAILURE:
            raise QueryFailedError(
                f"roqet failed with exit code {returncode}: {stderr}"
            )

        # Parse-only syntax checks produce no result document.
        boolean_value = None if "-n" in args else self._parse_ask_result(stdout)

        # Add metadata about warnings and exit code
        metadata = {
            "exit_code": returncode,
            "warnings_generated": returncode == ROQET_EXIT_WARNINGS,
            "stderr": stderr,
        }

        return QueryResult(
            content=stdout,
            result_type="boolean",
            count=1,
            boolean_value=boolean_value,
            format=result_format,
            metadata=metadata,
        )

    def execute_select_query(self, config: TestConfig) -> QueryResult:
        """Execute a SELECT query and return the result."""
        query_type = self.detect_query_type(config)
        if not query_type.is_select:
            raise ValueError("Query is not a SELECT query")

        # Determine output format based on expected result file
        result_format = self._determine_result_format(config)

        args = self.build_roqet_args(config, query_type, result_format)
        returncode, stdout, stderr = self._run_roqet(config, args)

        self.logger.debug(f"Roqet return code: {returncode}")
        self.logger.debug(f"Roqet stdout length: {len(stdout)}")
        self.logger.debug(f"Roqet stderr length: {len(stderr)}")
        if stdout:
            self.logger.debug(f"Roqet stdout (first 500 chars): {repr(stdout[:500])}")
        if stderr:
            self.logger.debug(f"Roqet stderr (first 500 chars): {repr(stderr[:500])}")

        if returncode == EXIT_FAILURE:
            raise QueryFailedError(
                f"roqet failed with exit code {returncode}: {stderr}"
            )

        # Extract variable order and count bindings
        try:
            # First try to get query from direct attribute (for tests)
            query_content = getattr(config, "query", None)
            if query_content is None:
                # Fall back to reading from file
                query_content = config.test_file.read_text()
        except (AttributeError, FileNotFoundError):
            query_content = ""
        vars_order = self._extract_variables_from_query(query_content)
        binding_count = self._count_bindings(stdout, result_format)

        # Add metadata about warnings and exit code
        metadata = {
            "exit_code": returncode,
            "warnings_generated": returncode == ROQET_EXIT_WARNINGS,
            "stderr": stderr,
        }

        return QueryResult(
            content=stdout,
            result_type="bindings",
            count=binding_count,
            vars_order=vars_order,
            format=result_format,
            metadata=metadata,
        )

    def _determine_result_format(self, config: TestConfig) -> str:
        """Determine the appropriate result format based on expected result file."""
        if config.test_type == TestType.CSV_RESULT_FORMAT_TEST.value:
            return "csv"
        if not config.result_file or not config.result_file.exists():
            return "csv"  # Default format

        # Check file extension first
        if config.result_file.suffix in RDF_FORMATS:
            return "turtle"
        elif config.result_file.suffix == ".srx":
            return "xml"
        elif config.result_file.suffix == ".srj":
            return "srj"
        elif config.result_file.suffix in (".csv", ".tsv"):
            return config.result_file.suffix[1:]

        # Read first few lines to detect format
        try:
            with open(config.result_file, "r") as f:
                first_line = f.readline().strip()

            if first_line.startswith("<?xml") or first_line.startswith("<sparql"):
                return "xml"  # SRX format
            elif first_line.startswith("{") or '"results"' in first_line:
                return "srj"  # SRJ/JSON format
            elif first_line.startswith("@prefix") or first_line.startswith("@base"):
                return "turtle"  # Turtle format
            else:
                return "csv"  # Default to CSV for other formats
        except Exception:
            return "csv"  # Fall back to CSV if detection fails

    def execute_srj_query(self, config: TestConfig) -> QueryResult:
        """Execute a query with SRJ output format."""
        query_type = self.detect_query_type(config)

        if query_type.is_ask:
            return self.execute_ask_query(config)
        elif query_type.is_select:
            return self.execute_select_query(config)
        else:
            raise ValueError("SRJ format only supported for ASK and SELECT queries")

    def execute_query(self, config: TestConfig) -> QueryResult:
        """Execute a query based on its type and return the result."""
        query_type = self.detect_query_type(config)

        if query_type.has_dataset:
            # roqet reads the graphs that are files
            graphs = dataset_graphs(
                config.test_file.read_text(encoding="utf-8"),
                config.test_file.absolute().as_uri(),
            )
            for iri in filter(is_file_uri, graphs):
                if not Path(unquote(urlsplit(iri).path)).is_file():
                    raise AbnormalExitError(f"Missing graph file {iri}")
            if any(path.suffix == ".trig" for path in config.data_files) and not all(
                is_file_uri(iri) for iri in graphs
            ):
                raise UnsupportedTestError(
                    "roqet cannot offer the named graphs of a TriG file to FROM"
                )

        if query_type.is_construct or query_type.is_describe:
            return self.execute_construct_query(config)
        elif query_type.is_ask:
            return self.execute_ask_query(config)
        elif query_type.is_select:
            return self.execute_select_query(config)
        else:
            # Default to SELECT for unknown query types
            return self.execute_select_query(config)

    def _parse_ask_result(self, output: str) -> bool:
        """Parse boolean result from XML or SRJ output."""
        return xml_boolean(output) if output.startswith("<") else json_boolean(output)

    def _extract_variables_from_query(self, query_content: str) -> List[str]:
        """Extract variable names from SELECT query."""
        # Simple regex to find variables in SELECT clause
        select_match = re.search(
            r"SELECT\s+(.+?)\s+WHERE", query_content, re.IGNORECASE | re.DOTALL
        )
        if not select_match:
            return []

        select_clause = select_match.group(1)
        # Find variables (words starting with ? or $)
        variables = re.findall(r"[?$](\w+)", select_clause)
        return variables

    def _count_bindings(self, output: str, format: str) -> int:
        """Count the number of bindings in the result."""
        if not output.strip():
            return 0
        if format == "turtle":
            return len(rdf_rows(output)[1])
        if format == "srj":
            return len(json.loads(output)["results"]["bindings"])
        if format == "xml":
            return len(ET.fromstring(output).findall(".//{*}result"))
        if format in ("csv", "tsv"):
            rows = csv.reader(
                io.StringIO(output), delimiter="," if format == "csv" else "\t"
            )
            next(rows, None)
            return sum(1 for _ in rows)
        raise ValueError(f"Unsupported result format: {format}")
