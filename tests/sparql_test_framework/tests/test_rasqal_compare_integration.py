#!/usr/bin/env python3
"""
Unit tests for rasqal-compare integration.

This module contains unit tests for the --use-rasqal-compare flag integration
in the SPARQL test runner.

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

import json
import os
import shutil
import subprocess
import tempfile
import unittest
import sys
import xml.etree.ElementTree as ET
from pathlib import Path
from unittest.mock import patch, MagicMock
import io

# Add parent directories to path for imports
sys.path.append(str(Path(__file__).parent.parent.parent.parent))
sys.path.append(str(Path(__file__).parent.parent.parent))

from test_base import SparqlTestFrameworkTestBase


class CommandLineTest(unittest.TestCase):
    def setUp(self):
        builddir = os.environ.get("RASQAL_TOP_BUILDDIR")
        if builddir:
            root = Path(builddir)
        else:
            root = Path(__file__).resolve().parents[3]
            cwd = Path.cwd()
            for parent in (cwd, *cwd.parents):
                if (parent / "src" / "rasqal.h").is_file():
                    root = parent
                    break
        self.tool = root / "utils" / self.tool_name
        if not self.tool.is_file():
            self.fail(
                f"Missing {self.tool}. Build the utilities or set "
                "RASQAL_TOP_BUILDDIR to the build root."
            )


class TestRoqetWarnings(CommandLineTest):
    tool_name = "roqet"

    def test_invalid_warning_level(self):
        for option in ("-W", "--warnings"):
            for level in ("", "-1", "101", "bad", "5x", " 7", "+7", "9" * 50):
                with self.subTest(option=option, level=level):
                    result = subprocess.run(
                        [self.tool, option, level, "-e", "ASK { VALUES ?v { 1 } }"],
                        capture_output=True,
                        text=True,
                    )
                    self.assertEqual(result.returncode, 1, result.stderr)
                    self.assertIn("warning level", result.stderr)

    def test_warning_status(self):
        query = "SELECT ?v ?unused WHERE { VALUES ?v { 1 } }"
        for options, status in (([], 2), (["-W", "0"], 0), (["-W", "50"], 2)):
            with self.subTest(options=options):
                result = subprocess.run(
                    [self.tool, *options, "-e", query], capture_output=True, text=True
                )
                self.assertEqual(result.returncode, status, result.stderr)
                self.assertEqual("Warning - " in result.stderr, status == 2, result.stderr)


class TestSyntaxWarnings(CommandLineTest):
    tool_name = "roqet"

    def test_syntax_warning_threshold(self):
        query = 'PREFIX a: <urn:a:> PREFIX a: <urn:a:> SELECT ?v WHERE { VALUES ?v { 1 } }'
        for level, status in ((None, 2), (29, 0), (30, 2), (31, 2)):
            with self.subTest(level=level):
                options = [] if level is None else ["-W", str(level)]
                result = subprocess.run(
                    [self.tool, *options, "-e", query], capture_output=True, text=True
                )
                self.assertEqual(result.returncode, status, result.stderr)
                self.assertEqual(
                    "PREFIX a can be defined only once" in result.stderr,
                    status == 2,
                    result.stderr,
                )


class TestRoqetResults(CommandLineTest):
    tool_name = "roqet"

    def read_results(self, format_name, content, output_format="tsv", *, options=()):
        with tempfile.NamedTemporaryFile() as results:
            results.write(content.encode("utf-8") if isinstance(content, str) else content)
            results.flush()
            return subprocess.run(
                [self.tool, "-q", *options, "-R", format_name, "-r", output_format, "-t", results.name],
                capture_output=True,
                text=True,
                encoding="utf-8",
                errors="replace",
                env=dict(os.environ, RASQAL_DEBUG_LEVEL="0"),
            )

    def test_sv_variable_headers(self):
        names = ("_", "9name", "café", "a·\u0301\u203f", "\U00010000")
        expected = "\t".join(f"?{name}" for name in names) + "\n"
        for format_name, header in (
            ("csv", ','.join(f'"{name}"' for name in names)),
            ("tsv", expected.rstrip("\n")),
        ):
            for ending in ("", "\r\n"):
                with self.subTest(format=format_name, ending=ending):
                    result = self.read_results(format_name, header + ending)
                    self.assertEqual(result.returncode, 0, result.stderr)
                    self.assertEqual(result.stdout, expected)

    def test_sv_legacy_header_prefixes(self):
        for fmt, content, expected in (
            ("tsv", "x", "?x\n"),
            ("tsv", "x\ty\n1\t2\n", "?x\t?y\n1\t2\n"),
            ("tsv", "?x\ty\n1\t2\n", "?x\t?y\n1\t2\n"),
            ("csv", "?x,?y\n1,2\n", "x,y\n1,2\n"),
            ("csv", 'x,"?y"\n', "x,y\n"),
        ):
            with self.subTest(fmt=fmt, content=content):
                result = self.read_results(fmt, content, fmt)
                self.assertEqual(result.returncode, 2, result.stderr)
                self.assertEqual(result.stderr.count("Warning"), 1)
                self.assertIn(f"{fmt.upper()} header", result.stderr)
                self.assertEqual(result.stdout, expected)
                quiet = self.read_results(fmt, content, fmt, options=("-W", "0"))
                self.assertEqual(quiet.returncode, 0, quiet.stderr)
                self.assertEqual(quiet.stderr, "")
                self.assertEqual(quiet.stdout, expected)

    def test_sv_rejects_invalid_variable_headers(self):
        for format_name, prefix in (("csv", b""), ("tsv", b"?")):
            bad_names = (
                b"<html><body><p>Not results</p></body></html>",
                b"two words", b"bad-name", b"bad.name", b"x\x00y",
                b"\xc3x", b"\xc1\x81", "·first".encode(), "\U000f0000".encode(),
            )
            for name in bad_names:
                with self.subTest(format=format_name, name=name):
                    result = self.read_results(format_name, prefix + name + b"\n")
                    self.assertEqual(result.returncode, 1, result.stderr)
                    self.assertEqual(result.stdout, "")

        for format_name, header in (
            ("csv", b"??x\n"), ("csv", b'"one,two"\n'), ("csv", b'"x"y\n'),
            ("csv", b"x,?x\n"), ("tsv", b"?x\tx\n"), ("tsv", b"bad-name\n"),
            ("tsv", b"$x\n"), ("tsv", b"?x\\y\n"),
        ):
            with self.subTest(format=format_name, header=header):
                result = self.read_results(format_name, header)
                self.assertEqual(result.returncode, 1, result.stderr)
                self.assertEqual(result.stdout, "")

    def test_tsv_rdf_bindings_round_trip(self):
        variables = ("typed", "lang", "custom", "escaped", "iri", "blank",
                     "empty", "missing", "integer", "decimal", "double", "boolean",
                     "typed_double")
        xsd = "http://www.w3.org/2001/XMLSchema#"
        content = "\t".join(f"?{name}" for name in variables) + "\n"
        content += "\t".join((
            f'"1"^^<{xsd}integer>', '"chat"@fr-CA', '"abc"^^<urn:custom>',
            r'"a\t\n\r\"\\\u00E9"', "<urn:example>", "_:node", '""', "",
            "7", "-.5", "1.2e3", "true", f'"2"^^<{xsd}double>',
        )) + "\n"
        expected = {
            "typed": ("literal", "1", {"datatype": xsd + "integer"}),
            "lang": ("literal", "chat", {"{http://www.w3.org/XML/1998/namespace}lang": "fr-ca"}),
            "custom": ("literal", "abc", {"datatype": "urn:custom"}),
            "escaped": ("literal", 'a\t\n\r"\\é', {}),
            "iri": ("uri", "urn:example", {}),
            "blank": ("bnode", "node", {}),
            "empty": ("literal", "", {}),
            "missing": ("unbound", "", {}),
            "integer": ("literal", "7", {"datatype": xsd + "integer"}),
            "decimal": ("literal", "-.5", {"datatype": xsd + "decimal"}),
            "double": ("literal", "1.2e3", {"datatype": xsd + "double"}),
            "boolean": ("literal", "true", {"datatype": xsd + "boolean"}),
            "typed_double": ("literal", "2", {"datatype": xsd + "double"}),
        }
        ns = "{http://www.w3.org/2005/sparql-results#}"
        serialized = self.read_results("tsv", content)
        self.assertEqual(serialized.returncode, 0, serialized.stderr)
        for source, tsv in (("original", content), ("round trip", serialized.stdout)):
            with self.subTest(source=source):
                result = self.read_results("tsv", tsv, "xml")
                self.assertEqual(result.returncode, 0, result.stderr)
                rows = ET.fromstring(result.stdout).findall(f"{ns}results/{ns}result")
                self.assertEqual(len(rows), 1)
                bindings = {
                    binding.attrib["name"]: (
                        term.tag[len(ns):], term.text or "", term.attrib,
                    )
                    for binding in rows[0] for term in binding
                }
                self.assertEqual(bindings, expected)

    def test_language_tag_length(self):
        for length, status in ((255, 0), (256, 1), (300, 1), (600, 1)):
            literal = '"x"@' + "a" * length
            query = 'SELECT ?v WHERE { BIND(%s AS ?v) }' % literal
            construct = 'CONSTRUCT { <urn:s> <urn:p> ?v } WHERE { BIND(%s AS ?v) }' % literal
            with self.subTest(length=length, source="tsv"):
                result = self.read_results("tsv", f"?v\n{literal}\n")
                self.assertEqual(result.returncode, status, result.stderr)
                self.assertNotIn("Sanitizer", result.stderr)
                self.assertEqual(result.stdout, "" if status else f"?v\n{literal}\n")
            if status:
                with self.subTest(length=length, source="tsv escaped"):
                    result = self.read_results(
                        "tsv", '?v\n"x\\"@"@a\\u0061' + "a" * (length - 2) + "\n")
                    self.assertEqual(result.returncode, 1, result.stderr)
                    self.assertNotIn("Sanitizer", result.stderr)
            for args in (["-r", "rdfxml", "-e", query], ["-r", "ntriples", "-e", construct]):
                with self.subTest(length=length, args=args[:2]):
                    result = subprocess.run([self.tool, "-q", *args],
                                            capture_output=True, text=True)
                    self.assertIn(result.returncode, (1, 2) if status else (0,),
                                  result.stderr)
                    self.assertNotIn("Sanitizer", result.stderr)
                    self.assertEqual("a" * 255 in result.stdout, not status)
            # Formats written without using RDF terms have no limit
            for format_name in ("tsv", "turtle"):
                with self.subTest(length=length, output=format_name):
                    result = subprocess.run([self.tool, "-q", "-r", format_name, "-e", query],
                                            capture_output=True, text=True)
                    self.assertEqual(result.returncode, 0, result.stderr)
                    self.assertNotIn("Sanitizer", result.stderr)
                    self.assertIn(literal, result.stdout)

    def test_sv_bad_row_after_good_rows(self):
        for format_name, sep, prefix in (("csv", ",", ""), ("tsv", "\t", "?")):
            header = f"{prefix}x{sep}{prefix}y\n"
            good = f"1{sep}2\n"
            for rows in (1, 5, 2000):
                for ending in ("3", "3\n", f"3\n{good}"):
                    with self.subTest(format=format_name, rows=rows, ending=ending):
                        result = self.read_results(format_name, header + good * rows + ending)
                        self.assertEqual(result.returncode, 1, result.stderr)
                        self.assertNotIn("Sanitizer", result.stderr)
                        self.assertEqual(result.stdout, "")
                with self.subTest(format=format_name, rows=rows):
                    result = self.read_results(format_name, header + good * rows, "csv")
                    self.assertEqual(result.returncode, 0, result.stderr)
                    self.assertNotIn("Sanitizer", result.stderr)
                    self.assertEqual(result.stdout.splitlines(), ["x,y"] + ["1,2"] * rows)

    def test_csv_fields_remain_strings(self):
        result = self.read_results("csv", 'uri,number,quoted,missing\r\n<urn:x>,7,"chat, ""hi""",\r\n')
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout,
                         '?uri\t?number\t?quoted\t?missing\n"<urn:x>"\t"7"\t"chat, \\"hi\\""\t\n')

    def test_sv_null_words_are_values(self):
        for word in ("NA", "NULL", "\\N"):
            escaped = word.replace("\\", "\\\\")
            for format_name, content in (
                ("csv", f"x,y\r\n{word},1\r\n,2\r\n"),
                ("csv", f'x,y\r\n"{word}",1\r\n"",2\r\n'),
                ("tsv", f'?x\t?y\n{word}\t"1"\n\t"2"\n'),
            ):
                with self.subTest(format=format_name, content=content):
                    result = self.read_results(format_name, content)
                    self.assertEqual(result.returncode, 0, result.stderr)
                    self.assertEqual(result.stdout, f'?x\t?y\n"{escaped}"\t"1"\n\t"2"\n')

    def test_sv_null_words_are_variable_names(self):
        for format_name, content in (
            ("csv", "NA,NULL\r\na,b\r\n"),
            ("csv", '"NA","NULL"\r\na,b\r\n'),
            ("tsv", '?NA\t?NULL\n"a"\t"b"\n'),
        ):
            with self.subTest(format=format_name, content=content):
                result = self.read_results(format_name, content)
                self.assertEqual(result.returncode, 0, result.stderr)
                self.assertEqual(result.stderr, "")
                self.assertEqual(result.stdout, '?NA\t?NULL\n"a"\t"b"\n')

    def test_rdf_results_syntax(self):
        rs = "http://www.w3.org/2001/sw/DataAccess/tests/result-set#"
        turtle = f'@prefix rs: <{rs}> .\n[] a rs:ResultSet ; rs:resultVariable "v" '
        rdfxml = (
            '<rdf:RDF xmlns:rdf="http://www.w3.org/1999/02/22-rdf-syntax-ns#"'
            f' xmlns:rs="{rs}"><rs:ResultSet>'
            "<rs:resultVariable>v</rs:resultVariable>%s</rs:ResultSet>"
        )
        row = (
            '<rs:solution rdf:parseType="Resource">'
            '<rs:binding rdf:parseType="Resource"><rs:variable>v</rs:variable>'
            "<rs:value>one</rs:value></rs:binding></rs:solution>"
        )
        turtle_row = (
            turtle
            + '; rs:solution [ rs:binding [ rs:variable "v" ; rs:value "one" ] ] .'
        )
        documents = {
            # format: (one row, one row then truncated, no rows)
            "turtle": (turtle_row, turtle_row + " <urn:a>", turtle + "."),
            "rdfxml": (
                rdfxml % row + "</rdf:RDF>",
                rdfxml % row,
                rdfxml % "" + "</rdf:RDF>",
            ),
        }
        help_text = subprocess.check_output([self.tool, "-h"], text=True)
        for format_name, (valid, truncated, empty) in documents.items():
            if format_name not in help_text.split():
                continue
            # Content that is a multiple of a read buffer needs care to finish
            for size in (0, 8191, 8192, 8193, 16384):
                with self.subTest(format=format_name, size=size):
                    result = self.read_results(format_name, valid.rjust(size))
                    self.assertEqual(result.stderr, "")
                    self.assertEqual(result.stdout, '?v\n"one"\n')
                    self.assertEqual(result.returncode, 0)

                    result = self.read_results(format_name, truncated.rjust(size))
                    self.assertEqual(result.stdout, "")
                    self.assertIn("Failed to read results from", result.stderr)
                    self.assertEqual(result.returncode, 1, result.stderr)

                    result = self.read_results(format_name, empty.rjust(size))
                    self.assertEqual(result.stderr, "")
                    self.assertEqual(result.returncode, 0)

    def test_turtle_final_chunk_diagnostics(self):
        if "turtle" not in subprocess.check_output([self.tool, "-h"], text=True).split():
            self.skipTest("Turtle reader is disabled")
        document = (
            "@prefix rs: <http://www.w3.org/2001/sw/DataAccess/tests/result-set#> .\n"
            '[] a rs:ResultSet ; rs:resultVariable "v" ; '
            'rs:solution [ rs:binding [ rs:variable "v" ; rs:value "one" ] ] .\n'
            "zz:a zz:b zz:c .\n"
        )
        for size in (0, 1024, 8192):
            with self.subTest(size=size):
                result = self.read_results("turtle", document.rjust(size))
                self.assertEqual(result.returncode, 1, result.stderr)
                errors = [line for line in result.stderr.splitlines() if "zz:a" in line]
                self.assertTrue(errors, result.stderr)
                self.assertEqual(len(errors), len(set(errors)), result.stderr)

    def test_srj_rejects_before_writing_results(self):
        help_text = subprocess.check_output([self.tool, "-h"], text=True)
        if "srj" not in help_text.split():
            self.skipTest("SRJ reader is disabled")
        output_formats = help_text.split("For variable bindings and boolean results:\n", 1)[1]
        output_formats = output_formats.split("For RDF graph results:", 1)[0]
        input_formats = help_text.split("Set input query results format to one of:\n", 1)[1]
        input_formats = input_formats.split("\n\n", 1)[0]
        # roqet currently validates -r with the reader flag.
        readable = {line.split()[0] for line in input_formats.splitlines() if line.strip()}
        formats = [line.split()[0] for line in output_formats.splitlines() if line.strip()]
        formats = [name for name in formats if name == "simple" or name in readable]

        head = {"vars": ["v"]}
        empty_uri = {
            "head": head, "results": {"bindings": [{"v": {"type": "uri", "value": ""}}]},
        }
        empty_blank = {
            "head": head, "results": {"bindings": [{"v": {"type": "bnode", "value": ""}}]},
        }
        empty_error = "Empty term member 'value' for variable 'v' in row 1"
        cases = (
            ("empty URI", empty_uri, empty_error),
            ("empty URI with extension", {"extension": 0, **empty_uri}, empty_error),
            ("empty blank node label", empty_blank, empty_error),
            ("ASK with variables", {"head": head, "boolean": True},
             "ASK results cannot contain 'head.vars'"),
        )
        with tempfile.TemporaryDirectory() as directory:
            source = Path(directory) / "invalid.srj"
            for name, document, error in cases:
                source.write_text(json.dumps(document))
                for output in formats:
                    with self.subTest(case=name, output=output):
                        result = subprocess.run(
                            [self.tool, "-q", "-R", "srj", "-t", source, "-r", output],
                            capture_output=True, text=True,
                        )
                        self.assertEqual(result.returncode, 1, result.stderr)
                        self.assertEqual(result.stdout, "")
                        self.assertIn(f"SRJ parse error: {error}\n", result.stderr)
                        self.assertEqual(result.stderr.count("SRJ parse error:"), 1, result.stderr)


class TestCompareQuery(CommandLineTest):
    tool_name = "rasqal-compare"

    def test_warning_level(self):
        with tempfile.TemporaryDirectory() as directory:
            query = Path(directory) / "query.rq"
            expected = Path(directory) / "expected.srx"
            query.write_text('SELECT ?v ?unused WHERE { VALUES ?v { "a" } }')
            expected.write_text(
                '<sparql xmlns="http://www.w3.org/2005/sparql-results#">'
                '<head><variable name="v"/><variable name="unused"/></head>'
                '<results><result><binding name="v"><literal>a</literal></binding>'
                '</result></results></sparql>'
            )
            command = [self.tool, "-e", expected, "-q", query]
            result = subprocess.run(command, capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertEqual(result.stderr.count("Warning:"), 1, result.stderr)

            counts = {"0": 0, "50": 1, "100": 2}
            for option in ("-w", "--warnings"):
                for level in (*counts, "101", "bad", " 7", "+7", None):
                    with self.subTest(option=option, level=level):
                        args = [*command, option]
                        if level is not None:
                            args.append(level)
                        result = subprocess.run(args, capture_output=True, text=True)
                        if level in counts:
                            self.assertEqual(result.returncode, 0, result.stderr)
                            self.assertEqual(
                                result.stderr.count("Warning:"), counts[level], result.stderr
                            )
                        else:
                            self.assertEqual(result.returncode, 2, result.stderr)

    def test_compare_syntax_warning(self):
        with tempfile.TemporaryDirectory() as directory:
            query = Path(directory) / "query.rq"
            expected = Path(directory) / "expected.srx"
            query.write_text(
                "PREFIX a: <urn:a:> PREFIX a: <urn:a:> ASK { VALUES ?v { 1 } }"
            )
            expected.write_text(
                '<sparql xmlns="http://www.w3.org/2005/sparql-results#">'
                '<head/><boolean>true</boolean></sparql>'
            )
            for level in (29, 30, 31):
                with self.subTest(level=level):
                    result = subprocess.run(
                        [self.tool, "-e", expected, "-q", query, "-w", str(level)],
                        capture_output=True,
                        text=True,
                    )
                    self.assertEqual(result.returncode, 0, result.stderr)
                    self.assertEqual(
                        "PREFIX a can be defined only once" in result.stderr,
                        level >= 30,
                        result.stderr,
                    )

    @unittest.skipUnless(shutil.which("valgrind"), "requires Valgrind")
    def test_help_version_cleanup(self):
        libtool = self.tool.parents[1] / "libtool"
        if not libtool.is_file():
            self.skipTest("requires the build's libtool wrapper")
        # An ASan runtime answers help=1 by listing its flags on stderr.
        probe = subprocess.run(
            [self.tool, "-V"],
            env={**os.environ, "ASAN_OPTIONS": "help=1"},
            capture_output=True,
            text=True,
        )
        if "AddressSanitizer" in probe.stderr:
            self.skipTest("Valgrind cannot run an AddressSanitizer build")
        for option in ("-h", "-V"):
            with self.subTest(option=option):
                result = subprocess.run(
                    [
                        libtool, "--mode=execute", "valgrind", "--quiet",
                        "--leak-check=full", "--errors-for-leak-kinds=definite,indirect",
                        "--error-exitcode=99", self.tool, option,
                    ],
                    capture_output=True,
                    text=True,
                )
                self.assertEqual(result.returncode, 0, result.stderr)
                self.assertTrue(result.stdout)

    def test_srj_results(self):
        help_text = subprocess.check_output([self.tool, "-h"], text=True)
        if "srj" not in help_text.split():
            self.skipTest("SRJ reader is disabled")
        empty = '{"head":{"vars":["v"]},"results":{"bindings":[]}}'
        full = empty.replace('[]', '[{"v":{"type":"literal","value":"a"}}]')
        ask = '{"head":{},"boolean":true}'
        with tempfile.TemporaryDirectory() as directory:
            expected = Path(directory) / "expected.srj"
            actual = Path(directory) / "actual.srj"
            for flags in ([], ["-R", "srj"]):
                for left, right, status in (
                    (full, full, 0), (empty, empty, 0), (full, empty, 1),
                    (full, full.replace('"a"', '"b"'), 1),
                    (ask, ask, 0), (ask, ask.replace("true", "false"), 1),
                    (empty, empty.replace("[]", "[{}]"), 1),
                    (empty, empty[:-1], 2), (full, full + " " * 2048 + "x", 2),
                    (ask, ask[:-1], 2), (ask, ask + " " * 2048 + "x", 2),
                    (empty, '{"head":{},"results":{}}', 2),
                    (ask, '{"head":{},"boolean":"false"}', 2),
                    (ask, full[:-1] + ',"boolean":true}', 2),
                ):
                    with self.subTest(flags=flags, right=right[:120], status=status):
                        expected.write_text(left)
                        actual.write_text(right)
                        result = subprocess.run(
                            [self.tool, *flags, "-e", expected, "-a", actual],
                            capture_output=True, text=True,
                        )
                        self.assertEqual(result.returncode, status, result.stderr)

    def test_srj_compatibility(self):
        help_text = subprocess.check_output([self.tool, "-h"], text=True)
        if "srj" not in help_text.split():
            self.skipTest("SRJ reader is disabled")

        term = {
            "type": "literal",
            "datatype": "http://www.w3.org/2001/XMLSchema#integer",
            "value": "42",
        }
        head = {"vars": ["v", "w"], "link": ["http://example.org/metadata"]}
        second_row = {"w": {"type": "uri", "value": "http://example.org/other"}}
        results = {"distinct": False, "ordered": True, "bindings": [{"v": term}, second_row]}
        document = {"head": head, "results": results}
        legacy = {**term, "type": "typed-literal"}
        term_cases = (
            ("legacy type", legacy, None),
            ("missing datatype", {"type": "typed-literal", "value": "42"},
             "Term type 'typed-literal' requires a non-empty 'datatype'"),
            ("empty datatype", {**legacy, "datatype": ""},
             "Term type 'typed-literal' requires a non-empty 'datatype'"),
            ("empty standard datatype", {**term, "datatype": ""},
             "Empty term member 'datatype'"),
            ("legacy with language", {"type": "typed-literal", "value": "42", "xml:lang": "en"},
             "Term type 'typed-literal' forbids 'xml:lang'"),
            ("legacy datatype and language", {**legacy, "xml:lang": "en"},
             "Term type 'typed-literal' forbids 'xml:lang'"),
            ("unknown scalar term member", {**term, "direction": "rtl"},
             "Unknown term member 'direction'"),
            ("unknown nested term member", {**term, "extra": {"value": ["ignored?"]}},
             "Unknown term member 'extra'"),
            ("unknown term type", {**term, "type": "triple"},
             "Unknown term type 'triple'"),
            ("empty URI term", {"type": "uri", "value": ""}, "Empty term member 'value'"),
            ("invalid term value", {**term, "value": None}, "Unexpected value for 'value'"),
        )
        cases = []
        for name, binding, diagnostic in term_cases:
            actual = {
                "head": head,
                "results": {**results, "bindings": [{"v": binding}, second_row]},
            }
            if diagnostic:
                diagnostic += " for variable 'v' in row 1"
            cases.append((name, json.dumps(actual), diagnostic))

        nested = {"head": {"vars": ["bogus"]}, "results": {"bindings": [None]}, "boolean": True}
        for _ in range(32):
            nested = {"extension": [False, 3.14, None, nested]}
        extensions = (
            ("string", "\x00"), ("number", 42), ("boolean", True), ("null", None),
            ("object", nested), ("array", ["x" * 2048, nested, [], {}]),
        )
        for scope in ("root", "head", "results"):
            for kind, value in extensions:
                if scope == "root":
                    actual = {"extension": value, **document}
                else:
                    actual = {**document, scope: {"extension": value, **document[scope]}}
                cases.append((f"{scope} {kind} extension", json.dumps(actual), None))

        for name in ("", "head\x00hidden"):
            actual = {**document, name: nested}
            cases.append((f"extension member {name!r}", json.dumps(actual), None))
        undeclared = {**results, "bindings": [{"unused": term}]}
        for actual in ({"head": head, "results": undeclared},
                       {"results": undeclared, "head": head}):
            cases.append((f"undeclared variable with {next(iter(actual))} first", json.dumps(actual),
                          "Variable 'unused' in row 1 is absent from 'head.vars'"))
        cases.extend((
            ("SELECT before ASK", json.dumps({**document, "boolean": True}),
             "Member 'boolean' conflicts with 'results'"),
            ("ASK before SELECT", json.dumps({"boolean": True, **document}),
             "Member 'results' conflicts with 'boolean'"),
            ("ASK with variables", json.dumps({"head": head, "boolean": True}),
             "ASK results cannot contain 'head.vars'"),
            ("ASK before variables", json.dumps({"boolean": True, "head": head}),
             "ASK results cannot contain 'head.vars'"),
            ("malformed extension", '{"extension":[false,], ' + json.dumps(document)[1:],
             "SRJ parse error:"),
        ))

        with tempfile.TemporaryDirectory() as directory:
            expected = Path(directory) / "expected.srj"
            actual = Path(directory) / "actual.srj"
            expected.write_text(json.dumps(document))
            for flags in ([], ["-R", "srj"]):
                for name, content, diagnostic in cases:
                    with self.subTest(flags=flags, case=name):
                        actual.write_text(content)
                        result = subprocess.run(
                            [self.tool, *flags, "-e", expected, "-a", actual],
                            capture_output=True, text=True,
                        )
                        self.assertEqual(result.returncode, 2 if diagnostic else 0, result.stderr)
                        if diagnostic:
                            self.assertIn(diagnostic, result.stderr)
                            self.assertEqual(result.stderr.count("SRJ parse error:"), 1, result.stderr)
                            self.assertNotIn("client cancelled parse", result.stderr)

    def test_srj_ask_extensions(self):
        help_text = subprocess.check_output([self.tool, "-h"], text=True)
        if "srj" not in help_text.split():
            self.skipTest("SRJ reader is disabled")
        with tempfile.TemporaryDirectory() as directory:
            expected = Path(directory) / "expected.srj"
            actual = Path(directory) / "actual.srj"
            expected.write_text('{"head":{},"boolean":false}')
            actual.write_text(json.dumps({
                "head": {"extension": [3, None], "link": []},
                "extension": {"results": {"bindings": [[]]}},
                "boolean": False,
            }))
            result = subprocess.run(
                [self.tool, "-R", "srj", "-e", expected, "-a", actual],
                capture_output=True, text=True,
            )
            self.assertEqual(result.returncode, 0, result.stderr)

    def test_header_only_bindings(self):
        with tempfile.TemporaryDirectory() as directory:
            for ext, header, other, invalid in (
                ("csv", b"v\r\n", b"w\r\n", (
                    b'"unfinished', b'v\n"unfinished', b'v\n1\n"unfinished', b"v,\n",
                )),
                ("tsv", b"?v\n", b"?w\n", (b"?\n", b"?v\t?v\n")),
            ):
                expected = Path(directory) / f"expected.{ext}"
                actual = Path(directory) / f"actual.{ext}"
                expected.write_bytes(header)
                legacy = b"v\n" if ext == "tsv" else b"?v\r\n"
                cases = [
                    (legacy, 0),
                    (header, 0), (header.rstrip(), 0), (other, 1),
                    (header + b"1", 1), (b"", 2), (b"\n", 2),
                ]
                cases.extend((data, 2) for data in invalid)
                for content, status in cases:
                    with self.subTest(ext=ext, content=content):
                        actual.write_bytes(content)
                        result = subprocess.run(
                            [self.tool, "-e", expected, "-a", actual],
                            capture_output=True, text=True,
                        )
                        self.assertEqual(result.returncode, status, result.stderr)
                        if content == legacy:
                            self.assertIn(f"{ext.upper()} header", result.stderr)

    def test_unsupported_options(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "results.csv"
            path.write_bytes(b"v\r\na\r\n")
            for flags in (["-i", "unused"], ["--input-format", "unused"],
                          ["-l", "unused"], ["--ignore-case"], ["-n"],
                          ["-t", "5"], ["--timeout", "5"],
                          ["-S", "10"], ["--signature-threshold", "10"],
                          ["-F", "turtle"], ["unexpected"]):
                with self.subTest(flags=flags):
                    result = subprocess.run(
                        [self.tool, "-e", path, "-a", path, *flags],
                        capture_output=True, text=True,
                    )
                    self.assertEqual(result.returncode, 2, result.stderr)
                    self.assertIn("for more information", result.stderr)

    def test_graph_results_unsupported(self):
        with tempfile.TemporaryDirectory() as directory:
            query = Path(directory) / "query.rq"
            expected = Path(directory) / "expected.ttl"
            expected.write_text('<urn:s> <urn:p> "b" .\n')
            for text in ('CONSTRUCT { <urn:s> <urn:p> "a" } WHERE {}',
                         'DESCRIBE <urn:s>'):
                with self.subTest(query=text):
                    query.write_text(text)
                    result = subprocess.run(
                        [self.tool, "-q", query, "-e", expected],
                        capture_output=True, text=True,
                    )
                    self.assertEqual(result.returncode, 2, result.stderr)
                    self.assertIn("RDF graph comparison is unsupported", result.stderr)
                    self.assertEqual(result.stdout, "")

            actual = Path(directory) / "actual.ttl"
            actual.write_text('<urn:s> <urn:p> "a" .\n')
            result = subprocess.run(
                [self.tool, "-a", actual, "-e", expected],
                capture_output=True, text=True,
            )
            self.assertEqual(result.returncode, 2, result.stderr)

    def test_input_formats(self):
        help_text = subprocess.check_output([self.tool, "-h"], text=True)
        with tempfile.TemporaryDirectory() as directory:
            data = Path(directory) / "data.nt"
            data.write_text('@prefix x: <urn:> . x:s x:p "a" .\n')
            query = Path(directory) / "query.rq"
            query.write_text("SELECT ?v WHERE { ?s <urn:p> ?v }")
            expected = Path(directory) / "results.srx"
            expected.write_bytes(b"v\r\na\r\n")
            forms = [("-F", "-d", "-R"), ("-F", "-s", "-R")]
            if "--format" in help_text:
                forms.append(("--format", "--source", "--results-input-format"))
            for data_option, source, results_option in forms:
                for rdf, bindings, status in (
                    ("turtle", "csv", 0), ("ntriples", "csv", 2),
                    ("turtle", "xml", 2), ("invalid", "csv", 2),
                    ("turtle", "invalid", 2),
                ):
                    with self.subTest(option=data_option, rdf=rdf, bindings=bindings):
                        result = subprocess.run(
                            [self.tool, data_option, rdf, results_option, bindings,
                             "-q", query, source, data, "-e", expected],
                            capture_output=True, text=True,
                        )
                        self.assertEqual(result.returncode, status, result.stderr)

    def test_diff_formats(self):
        help_text = subprocess.check_output([self.tool, "-h"], text=True)
        with tempfile.TemporaryDirectory() as directory:
            expected = Path(directory) / "expected.csv"
            actual = Path(directory) / "actual.csv"
            expected.write_bytes(b"v\r\na\r\n")
            actual.write_bytes(b"v\r\nb\r\n")
            for option, marker in (
                ("-j", '"equal": false'), ("--json", '"equal": false'),
                ("-x", "<equal>false</equal>"), ("--xml", "<equal>false</equal>"),
                ("-k", "comparison result: different"),
                ("--debug", "comparison result: different"),
            ):
                if option.startswith("--") and option not in help_text:
                    continue
                with self.subTest(option=option):
                    result = subprocess.run(
                        [self.tool, option, "-e", expected, "-a", actual],
                        capture_output=True, text=True,
                    )
                    self.assertEqual(result.returncode, 1, result.stderr)
                    self.assertIn(marker, result.stdout)
                    self.assertNotIn("triple_differences", result.stdout)
                    self.assertNotIn("triple differences", result.stdout)
                    if option in ("-j", "--json"):
                        parsed = json.loads(result.stdout)
                        self.assertFalse(parsed["equal"])
                        self.assertGreater(parsed["differences_count"], 0)
                    elif option in ("-x", "--xml"):
                        root = ET.fromstring(result.stdout)
                        self.assertEqual(root.findtext("equal"), "false")

    def test_order_sensitive(self):
        xml = (
            '<sparql xmlns="http://www.w3.org/2005/sparql-results#">'
            '<head><variable name="x"/><variable name="y"/></head>'
            '<results>{}</results></sparql>'
        )
        row = '<result><binding name="y"><literal>{}</literal></binding></result>'
        with tempfile.TemporaryDirectory() as directory:
            expected = Path(directory) / "expected.srx"
            actual = Path(directory) / "actual.srx"
            expected.write_text(xml.format(row.format("a") + row.format("b")))
            actual.write_text(xml.format(row.format("b") + row.format("a")))
            for flags, status in [([], 0), (["-o"], 1), (["--order-sensitive"], 1)]:
                with self.subTest(flags=flags):
                    result = subprocess.run(
                        [self.tool, *flags, "-e", expected, "-a", actual],
                        capture_output=True, text=True,
                    )
                    self.assertEqual(result.returncode, status, result.stderr)

    def test_boolean_xml(self):
        xml = (
            '<sparql xmlns="http://www.w3.org/2005/sparql-results#">'
            '<head><link href="ask.rq"/></head><boolean>{}</boolean></sparql>'
        )
        with tempfile.TemporaryDirectory() as directory:
            expected = Path(directory) / "expected.srx"
            actual = Path(directory) / "actual.xml"
            expected.write_text(xml.format("true"))
            for value, status in [("true", 0), ("false", 1), ("invalid", 2)]:
                actual.write_text(xml.format(value))
                result = subprocess.run(
                    [self.tool, "-e", expected, "-a", actual],
                    capture_output=True, text=True,
                )
                self.assertEqual(result.returncode, status, result.stderr)

    def test_ask_query(self):
        with tempfile.TemporaryDirectory() as directory:
            data = Path(directory) / "data.nt"
            query = Path(directory) / "ask.rq"
            expected = Path(directory) / "expected.srx"
            data.write_text('<urn:a> <urn:p> "a" .\n')
            for value, answer in [("a", "true"), ("b", "false")]:
                with self.subTest(answer=answer):
                    query.write_text(f'ASK {{ ?s <urn:p> "{value}" }}')
                    expected.write_text(
                        '<sparql xmlns="http://www.w3.org/2005/sparql-results#">'
                        f"<head/><boolean>{answer}</boolean></sparql>"
                    )
                    result = subprocess.run(
                        [self.tool, "-q", query, "-d", data, "-e", expected],
                        capture_output=True, text=True,
                    )
                    self.assertEqual(result.returncode, 0, result.stderr + result.stdout)

    def test_malformed_xml(self):
        with tempfile.TemporaryDirectory() as directory:
            broken = Path(directory) / "broken.srx"
            broken.write_text('<sparql><head/></broken>')
            result = subprocess.run(
                [self.tool, "-e", broken, "-a", broken],
                capture_output=True, text=True,
            )
            self.assertEqual(result.returncode, 2)
            self.assertEqual(result.stderr.count("XML parser error"), 1, result.stderr)

    def test_query_against_stored_results(self):
        with tempfile.TemporaryDirectory() as directory:
            data = Path(directory) / "data.nt"
            query = Path(directory) / "query.rq"
            expected = Path(directory) / "expected.srx"
            data.write_text('<urn:a> <urn:p> "a" .\n<urn:b> <urn:p> "a" .\n')
            row = '<result><binding name="v"><literal>a</literal></binding></result>'
            for modifier, limit, rows, status in [
                ("", "", 2, 0),
                ("DISTINCT", "", 1, 0),
                ("DISTINCT", "LIMIT 0 OFFSET 2", 0, 0),
                ("DISTINCT", "", 0, 1),
            ]:
                with self.subTest(modifier=modifier, limit=limit, rows=rows):
                    query.write_text(
                        f"SELECT {modifier} ?v WHERE {{ ?s <urn:p> ?v }} {limit}"
                    )
                    expected.write_text(
                        '<sparql xmlns="http://www.w3.org/2005/sparql-results#">'
                        '<head><variable name="v"/></head>'
                        f"<results>{row * rows}</results></sparql>"
                    )
                    result = subprocess.run(
                        [self.tool, "-q", query, "-d", data, "-e", expected],
                        capture_output=True, text=True,
                    )
                    self.assertEqual(result.returncode, status, result.stderr + result.stdout)


class TestRasqalCompareIntegration(SparqlTestFrameworkTestBase):
    """Test the rasqal-compare integration functionality."""

    def setUp(self):
        """Set up test fixtures."""
        super().setUp()
        from sparql_test_framework.runners import sparql

        self.runner = sparql.SparqlTestRunner()

    def test_use_rasqal_compare_flag_parsing(self):
        """Test that the --use-rasqal-compare flag is properly parsed."""
        parser = self.runner.setup_argument_parser()
        test_args = ["--manifest-file", "test.ttl", "--use-rasqal-compare"]

        args = parser.parse_args(test_args)
        self.assertTrue(args.use_rasqal_compare)

    def test_use_rasqal_compare_flag_default(self):
        """Test that the flag defaults to False when not specified."""
        parser = self.runner.setup_argument_parser()
        test_args = ["--manifest-file", "test.ttl"]

        args = parser.parse_args(test_args)
        self.assertFalse(args.use_rasqal_compare)

    def test_use_rasqal_compare_help_output(self):
        """Test that the help output includes the new flag."""
        parser = self.runner.setup_argument_parser()

        # Capture help output
        help_output = io.StringIO()
        parser.print_help(file=help_output)
        help_text = help_output.getvalue()

        self.assertIn("--use-rasqal-compare", help_text)

    def test_use_rasqal_compare_flag_description(self):
        """Test that the flag has a proper description in help."""
        parser = self.runner.setup_argument_parser()

        # Capture help output
        help_output = io.StringIO()
        parser.print_help(file=help_output)
        help_text = help_output.getvalue()

        # Check that the flag appears in the help text with some context
        self.assertIn("--use-rasqal-compare", help_text)
        # The help should mention something about rasqal-compare
        self.assertIn("rasqal-compare", help_text)

    def test_use_rasqal_compare_with_other_flags(self):
        """Test that the flag works correctly with other flags."""
        parser = self.runner.setup_argument_parser()
        test_args = [
            "--manifest-file",
            "test.ttl",
            "--use-rasqal-compare",
            "-d",
            "-d",
            "--preserve",
        ]

        args = parser.parse_args(test_args)
        self.assertTrue(args.use_rasqal_compare)
        self.assertEqual(args.debug, 2)
        self.assertTrue(args.preserve)


if __name__ == "__main__":
    unittest.main()
