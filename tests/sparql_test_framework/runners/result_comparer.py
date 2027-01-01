"""
ResultComparer class for handling result comparison logic.

This module provides the ResultComparer class that handles result comparison
for different result types including graphs, bindings, boolean values, and SRJ.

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
import re
from pathlib import Path
from typing import Optional

from ..config import TestConfig
from ..test_types import TestType
from .rdf_results import (
    RDF_FORMATS, XSD_STRING, equivalent, json_boolean, json_rows, rdf_boolean, rdf_rows,
    same_bindings, triples, xml_boolean, xml_rows,
)
from ..utils import find_tool


def expected_boolean(content: str, source: Optional[Path]) -> bool:
    """Decode an ASK expectation according to its result format."""
    if source is None or source.suffix == ".srj":
        return json_boolean(content)
    if source.suffix in RDF_FORMATS:
        return rdf_boolean(content, source)
    if source.suffix == ".srx" or content.lstrip().startswith("<"):
        return xml_boolean(content)
    raise ValueError(f"Unsupported ASK result format: {source.suffix}")


_TSV_STRING = re.compile(r'("(?:[^"\\]|\\.)*")\^\^<' + re.escape(XSD_STRING) + '>')


def _tsv_term(field: str) -> str:
    """Omit an explicit xsd:string datatype without decoding the lexical form."""
    match = _TSV_STRING.fullmatch(field)
    return match.group(1) if match else field


def tabular_rows(content: str, fmt: str, ordered: bool):
    """Read CSV records or TSV fields, which use RDF quoting rules."""
    stream = io.StringIO(content, newline="")
    if fmt == "tsv":
        records = csv.reader(stream, delimiter="\t", quoting=csv.QUOTE_NONE)
    else:
        records = csv.reader(stream, strict=True)
    header = next(records, None)
    if not header or not all(header):
        raise ValueError(f"Missing {fmt.upper()} header")
    # Exclude ASCII punctuation while allowing Unicode variable names.
    pattern = r"(?:[A-Za-z0-9_]|[^\x00-\x7f])+"
    if fmt == "tsv":
        pattern = r"\?" + pattern
    for column in header:
        if not re.fullmatch(pattern, column):
            raise ValueError(f"Invalid {fmt.upper()} variable name: {column!r}")
    rows = []
    for row in records:
        if not row and len(header) == 1:
            row = [""]  # A single unbound variable.
        if len(row) != len(header):
            raise ValueError(f"Wrong field count on {fmt.upper()} line {records.line_num}")
        rows.append(tuple(map(_tsv_term, row)) if fmt == "tsv" else tuple(row))
    return header, rows, ordered


def check_expected(content: str, query_type, config: TestConfig) -> None:
    """Raise an error if an expected result is not one for the query.

    This is for a query that failed, which leaves nothing to compare it with.
    """
    path = config.result_file
    suffix = path.suffix if path else ""
    if query_type.is_construct or query_type.is_describe:
        triples(content, path)
    elif query_type.is_ask:
        expected_boolean(content, path)
    elif config.test_type == TestType.CSV_RESULT_FORMAT_TEST.value:
        tabular_rows(content, "csv", False)
    elif suffix in (".csv", ".tsv"):
        tabular_rows(content, suffix[1:], False)
    elif suffix in RDF_FORMATS:
        rdf_rows(content, path)
    elif suffix == ".srj":
        json_rows(content)
    elif suffix == ".srx" or content.lstrip().startswith(("<?xml", "<sparql")):
        xml_rows(content)


class ComparisonResult:
    """Represents the result of a comparison operation."""

    def __init__(
        self,
        is_match: bool,
        diff_output: Optional[str] = None,
        error_message: Optional[str] = None,
        comparison_method: str = "unknown",
    ):
        self.is_match = is_match
        self.diff_output = diff_output
        self.error_message = error_message
        self.comparison_method = comparison_method


class ResultComparer:
    """Handles result comparison logic for different result types."""

    def __init__(self, use_rasqal_compare: bool = False):
        self.use_rasqal_compare = use_rasqal_compare
        self.logger = logging.getLogger(__name__)

        # Initialize comparison tools
        self.rasqal_compare_path = None
        if self.use_rasqal_compare:
            self.rasqal_compare_path = self._ensure_rasqal_compare_available()

    def _ensure_rasqal_compare_available(self) -> str:
        """Ensure rasqal-compare tool is available."""
        if self.rasqal_compare_path:
            return self.rasqal_compare_path

        path = find_tool("rasqal-compare")
        if not path:
            raise RuntimeError("rasqal-compare tool not found but required")

        self.rasqal_compare_path = path
        return path

    def compare_results(
        self, actual: str, expected: str, result_type: str, config: TestConfig
    ) -> ComparisonResult:
        """Compare actual and expected results based on result type."""
        try:
            if result_type == "graph":
                return self.compare_graph_results(actual, expected, config)
            elif result_type == "bindings":
                path = config.result_file
                lax = config.cardinality_mode == "lax"
                csv_test = config.test_type == TestType.CSV_RESULT_FORMAT_TEST.value
                if csv_test or (path and path.suffix in (".csv", ".tsv")):
                    fmt = "csv" if csv_test else path.suffix[1:]
                    match = same_bindings(
                        tabular_rows(actual, fmt, csv_test),
                        tabular_rows(expected, fmt, csv_test),
                        lax,
                    )
                    return ComparisonResult(
                        match, None if match else self._generate_simple_diff(actual, expected),
                        comparison_method=fmt,
                    )
                if path and path.suffix in RDF_FORMATS:
                    match = same_bindings(rdf_rows(actual), rdf_rows(expected, path), lax)
                    return ComparisonResult(
                        match, None if match else self._generate_simple_diff(actual, expected),
                        comparison_method="rdf-bindings",
                    )
                if path and path.suffix == ".srj":
                    return self.compare_srj_results(actual, expected, config)
                # The XML declaration is optional in SRX documents.
                if (
                    (path and path.suffix == ".srx")
                    or actual.lstrip().startswith(("<?xml", "<sparql"))
                    or expected.lstrip().startswith(("<?xml", "<sparql"))
                ):
                    return self.compare_srx_results(actual, expected, config)
                else:
                    return self.compare_bindings_results(actual, expected, config)
            elif result_type == "boolean":
                # roqet writes ASK results as XML or JSON
                read = xml_boolean if actual.startswith("<") else json_boolean
                return self.compare_boolean_results(
                    read(actual), expected_boolean(expected, config.result_file)
                )
            elif result_type == "srj":
                return self.compare_srj_results(actual, expected, config)
            else:
                return ComparisonResult(
                    is_match=False,
                    error_message=f"Unknown result type: {result_type}",
                    comparison_method="unknown",
                )
        except Exception as e:
            self.logger.error(f"Error during result comparison: {e}")
            return ComparisonResult(
                is_match=False, error_message=str(e), comparison_method="error"
            )

    def compare_graph_results(
        self, actual: str, expected: str, config: TestConfig
    ) -> ComparisonResult:
        """Compare graph results (N-Triples, Turtle, etc.)."""
        # rasqal-compare only accepts SELECT and ASK results.
        source = config.result_file if isinstance(config.result_file, Path) else None
        match = equivalent(triples(actual), triples(expected, source))
        return ComparisonResult(
            match, None if match else self._generate_simple_diff(actual, expected),
            comparison_method="rdf",
        )

    def _generate_simple_diff(self, actual: str, expected: str) -> str:
        """Generate simple diff output for debugging."""
        actual_lines = actual.splitlines()
        expected_lines = expected.splitlines()

        diff_output = []
        diff_output.append("=== ACTUAL ===")
        diff_output.extend(actual_lines)
        diff_output.append("=== EXPECTED ===")
        diff_output.extend(expected_lines)

        return "\n".join(diff_output)

    def compare_bindings_results(
        self, actual: str, expected: str, config: TestConfig
    ) -> ComparisonResult:
        """Compare bindings results (CSV, TSV, etc.)."""
        try:
            # Normalize bindings content
            actual_normalized = self._normalize_bindings_content(actual)
            expected_normalized = self._normalize_bindings_content(expected)

            is_match = actual_normalized == expected_normalized

            if is_match:
                return ComparisonResult(is_match=True, comparison_method="bindings")
            else:
                # Generate diff output
                diff_output = self._generate_bindings_diff(
                    actual_normalized, expected_normalized
                )
                return ComparisonResult(
                    is_match=False,
                    diff_output=diff_output,
                    comparison_method="bindings",
                )

        except Exception as e:
            return ComparisonResult(
                is_match=False,
                error_message=f"Error comparing bindings: {e}",
                comparison_method="bindings",
            )

    def _normalize_bindings_content(self, content: str) -> str:
        """Normalize bindings content for comparison."""
        # Split into lines, strip whitespace, filter empty lines, and sort
        lines = [line.strip() for line in content.splitlines() if line.strip()]
        lines.sort()
        return "\n".join(lines)

    def _generate_bindings_diff(self, actual: str, expected: str) -> str:
        """Generate diff output for bindings comparison."""
        diff_output = []
        diff_output.append("=== ACTUAL BINDINGS ===")
        diff_output.extend(actual.splitlines())
        diff_output.append("=== EXPECTED BINDINGS ===")
        diff_output.extend(expected.splitlines())

        return "\n".join(diff_output)

    def compare_boolean_results(self, actual: bool, expected: bool) -> ComparisonResult:
        """Compare boolean results."""
        is_match = actual == expected

        if is_match:
            return ComparisonResult(is_match=True, comparison_method="boolean")
        else:
            diff_output = f"Expected: {expected}, Got: {actual}"
            return ComparisonResult(
                is_match=False, diff_output=diff_output, comparison_method="boolean"
            )

    def compare_srj_results(
        self, actual: str, expected: str, config: TestConfig
    ) -> ComparisonResult:
        """Compare SRJ results."""
        try:
            lax = config.cardinality_mode == "lax"
            if same_bindings(json_rows(actual), json_rows(expected), lax):
                return ComparisonResult(is_match=True, comparison_method="srj")
            else:
                # Generate diff output
                diff_output = self._generate_srj_diff(actual, expected)
                return ComparisonResult(
                    is_match=False, diff_output=diff_output, comparison_method="srj"
                )

        except Exception as e:
            return ComparisonResult(
                is_match=False,
                error_message=f"Error comparing SRJ results: {e}",
                comparison_method="srj",
            )

    def compare_srx_results(
        self, actual: str, expected: str, config: TestConfig
    ) -> ComparisonResult:
        """Compare SRX (SPARQL Results XML) results."""
        try:
            lax = config.cardinality_mode == "lax"
            if same_bindings(xml_rows(actual), xml_rows(expected), lax):
                return ComparisonResult(is_match=True, comparison_method="srx")
            return ComparisonResult(
                is_match=False,
                diff_output=self._generate_srx_diff(actual, expected),
                comparison_method="srx",
            )

        except Exception as e:
            return ComparisonResult(
                is_match=False,
                error_message=f"Error comparing SRX results: {e}",
                comparison_method="srx",
            )

    def _generate_srj_diff(self, actual: str, expected: str) -> str:
        """Generate diff output for SRJ comparison."""
        diff_output = []
        diff_output.append("=== ACTUAL SRJ ===")
        diff_output.extend(actual.splitlines())
        diff_output.append("=== EXPECTED SRJ ===")
        diff_output.extend(expected.splitlines())

        return "\n".join(diff_output)

    def _generate_srx_diff(self, actual: str, expected: str) -> str:
        """Generate diff output for SRX comparison."""
        diff_output = []
        diff_output.append("=== ACTUAL SRX ===")
        diff_output.extend(actual.splitlines())
        diff_output.append("=== EXPECTED SRX ===")
        diff_output.extend(expected.splitlines())

        return "\n".join(diff_output)
