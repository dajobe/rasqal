#!/usr/bin/env python3
"""
Unit tests for the SPARQL test runner.

This module tests the SparqlTestRunner class and its functionality.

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

from contextlib import contextmanager
import io
import logging
from pathlib import Path
from tempfile import TemporaryDirectory
from types import SimpleNamespace
import unittest
from unittest.mock import patch

import sys
import os

sys.path.insert(0, os.path.dirname(os.path.dirname(__file__)))
from test_base import SparqlTestFrameworkTestBase
from sparql_test_framework.config import TestConfig
from sparql_test_framework.runners import SparqlTestRunner
from sparql_test_framework.runners.orchestrator import (
    ResultParser, TestResultDeterminer, format_testsuite_result,
)
from sparql_test_framework.runners.sparql import run_single_test
from sparql_test_framework.manifest import ManifestParser
from sparql_test_framework.runners.query_executor import QueryExecutor, QueryResult
from sparql_test_framework.runners.rdf_results import rdf_rows, same_bindings
from sparql_test_framework.test_types import (
    EXIT_COMPARISON_ERROR, EXIT_FAILURE, EXIT_SUCCESS, EXIT_USAGE_ERROR,
    ROQET_EXIT_WARNINGS, Namespaces, TestResult, TestType,
)


class TestSparqlTestRunner(SparqlTestFrameworkTestBase):
    """Test the SparqlTestRunner class."""

    @contextmanager
    def captured_comparison_errors(self):
        """Collect the errors that the result comparer logs, without printing them."""
        prefix = "Error during result comparison: "
        errors = []

        def record(message):
            self.assertTrue(message.startswith(prefix), message)
            errors.append(message[len(prefix):])

        logger = logging.getLogger("sparql_test_framework.runners.result_comparer")
        with patch.object(logger, "error", side_effect=record):
            yield errors

    def test_comparison_outcomes(self):
        runner = SparqlTestRunner()
        runner.args = SimpleNamespace(use_rasqal_compare=False)
        runner.setup_components()
        xml = '<sparql xmlns="http://www.w3.org/2005/sparql-results#"><head/><results/></sparql>'
        different = xml.replace("<results/>", "<results><result/></results>")
        rdf = f"@prefix rs: <{Namespaces.RS}> . [] a rs:ResultSet"
        with TemporaryDirectory() as directory:
            query = Path(directory) / "query.rq"
            for kind, expect, mismatch, match in (
                (TestType.QUERY_EVALUATION_TEST, TestResult.PASSED, "failed", "passed"),
                (TestType.XFAIL_TEST, TestResult.XFAILED, "xfailed", "uxpassed"),
            ):
                for suffix, actual, expected, outcome in (
                    (None, xml, None, "error"),
                    (".missing", xml, None, "error"),
                    (".srx", xml, "<sparql>", "error"),
                    (".srx", "<sparql>", xml, "error"),
                    (".srx", xml, "<other/>", "error"),
                    (".srj", '{"head":{"vars":[]},"results":{"bindings":[]}}', "{", "error"),
                    (".ttl", rdf + " .", rdf + " ; rs:boolean true .", "error"),
                    (".csv", "x\n1\n", "", "error"),
                    (".csv", "x\n1\n", "{garbage}", "error"),
                    (".csv", "x\n1\n", 'x\n"unclosed', "error"),
                    (".csv", "x\n1\n", "x\n2\n", mismatch),
                    (".tsv", "?x\n1\n", "", "error"),
                    (".tsv", "?x\n1\n", "1\n", "error"),
                    (".tsv", "?x\n1\n", "?x\n1\t2\n", "error"),
                    (".tsv", "?x\n1\n", "?x\n2\n", mismatch),
                    (".srx", xml, different, mismatch),
                    (".srx", xml, xml, match),
                ):
                    with self.subTest(kind=kind, suffix=suffix, expected=expected):
                        path = query.with_suffix(suffix) if suffix else None
                        if expected is not None:
                            path.write_text(expected)
                        config = TestConfig(
                            "comparison", query.as_uri(), query, expect,
                            test_type=kind.value, result_file=path,
                        )
                        fmt = runner.query_executor._determine_result_format(config)
                        if suffix in (".csv", ".tsv"):
                            self.assertEqual(fmt, suffix[1:])
                        result = QueryResult(actual, "bindings", format=fmt)
                        with patch.object(
                            QueryExecutor, "execute_query", return_value=result
                        ), self.captured_comparison_errors() as errors:
                            summaries = (
                                run_single_test(config, 0),
                                runner.run_single_test_with_components(config),
                            )
                        if outcome != "error":
                            self.assertEqual(errors, [])
                        for error in errors:
                            self.assertIn(error, summaries[0]["stderr"])
                        for summary in summaries:
                            if outcome == "error":
                                self.assertEqual(summary["result"], "failed")
                                self.assertFalse(summary["is_success"])
                                self.assertIn(str(path or "Missing"), summary["stderr"])
                                self.assertEqual(summary["stderr"], summary["detail_message"])
                            else:
                                self.assertEqual(summary["result"], outcome)
                                self.assertEqual(summary["is_success"], outcome != "failed")
                                self.assertEqual(bool(summary["diff"]), outcome == mismatch)

    def test_comparison_error_survives_suite_accounting(self):
        output = io.StringIO()
        with TemporaryDirectory() as directory:
            root = Path(directory)
            manifest = root / "manifest.ttl"
            manifest.write_text(f"""
                @prefix mf: <{Namespaces.MF}> .
                @prefix qt: <{Namespaces.QT}> .
                @prefix t: <{Namespaces.T}> .
                <> a mf:Manifest ; mf:entries (
                  [ a t:XFailTest ; mf:name "broken" ;
                    mf:action [ qt:query <query.rq> ] ; mf:result <missing.srx> ]
                ) .
            """)
            (root / "query.rq").write_text("SELECT (1 AS ?x) WHERE {}")
            argv = ["run-sparql-tests", "-m", str(manifest), directory]
            with patch.object(sys, "argv", argv), patch(
                "sys.stdout", output
            ), self.assertLogs("sparql_test_framework.runners.sparql", "INFO") as logs:
                code = SparqlTestRunner().main()
        self.assertEqual(code, EXIT_COMPARISON_ERROR)
        self.assertIn("FAILED: broken", logs.output[-1])
        self.assertIn("Failed: 1", output.getvalue())
        parsed = ResultParser.parse_execution_result(
            code, output.getvalue(), "run-sparql-tests", "broken", SimpleNamespace()
        )
        final = TestResultDeterminer.determine_final_result(
            parsed, TestResult.XFAILED, parsed["actual_run_status"], {}
        )
        self.assertEqual(final["result"], "failed")
        summary = io.StringIO()
        format_testsuite_result(summary, {"failed": [final]}, "", False)
        self.assertIn("missing.srx", summary.getvalue())

    def test_runner_exit_status(self):
        for command, code, expected in (
            ("run-sparql-tests", EXIT_SUCCESS, TestResult.PASSED),
            ("run-sparql-tests", EXIT_FAILURE, TestResult.FAILED),
            ("run-sparql-tests", EXIT_USAGE_ERROR, TestResult.FAILED),
            ("roqet", ROQET_EXIT_WARNINGS, TestResult.PASSED),
        ):
            with self.subTest(command=command, code=code):
                parsed = ResultParser.parse_execution_result(
                    code, "", command, "example", SimpleNamespace()
                )
                self.assertEqual(parsed["actual_run_status"], expected)

    def test_comparison_exit_status(self):
        for command, code, log, expected in (
            ("run-sparql-tests", EXIT_COMPARISON_ERROR, "", "failed"),
            ("run-sparql-tests", EXIT_COMPARISON_ERROR, "Cannot read fixture", "failed"),
            ("run-sparql-tests", EXIT_FAILURE, "Comparison error: old wording", "xfailed"),
            ("other-runner", EXIT_COMPARISON_ERROR, "Comparison error: unrelated", "xfailed"),
        ):
            with self.subTest(command=command, code=code, log=log):
                parsed = ResultParser.parse_execution_result(
                    code, log, command, "example", SimpleNamespace()
                )
                final = TestResultDeterminer.determine_final_result(
                    parsed, TestResult.XFAILED, parsed["actual_run_status"], {}
                )
                self.assertEqual(final["result"], expected)
                self.assertTrue(final["detail"])

    def test_graph_with_rasqal_compare_enabled(self):
        from sparql_test_framework.runners.result_comparer import ResultComparer

        config = SimpleNamespace(result_file=None)
        with patch("sparql_test_framework.runners.result_comparer.find_tool",
                   return_value="rasqal-compare"):
            comparer = ResultComparer(use_rasqal_compare=True)
        expected = '_:a <urn:p> "a" .'
        for value, equal in (("a", True), ("b", False)):
            actual = f'_:b <urn:p> "{value}" .'
            result = comparer.compare_results(actual, expected, "graph", config)
            self.assertEqual(result.comparison_method, "rdf", result.error_message)
            self.assertEqual(result.is_match, equal)
        with self.captured_comparison_errors() as errors:
            result = comparer.compare_results("", "bad", "graph", config)
        self.assertFalse(result.is_match)
        self.assertIn("Cannot parse RDF result", result.error_message)
        self.assertEqual(errors, [result.error_message])

    def test_csv_manifest_results(self):
        root = Path(__file__).resolve().parents[3] / "sparql/sparql11-test-suite/csv-tsv-res"
        configs = ManifestParser(root / "manifest.ttl").get_tests(root)
        csv_tests = [
            config for config in configs
            if config.test_type == TestType.CSV_RESULT_FORMAT_TEST.value
        ]
        self.assertEqual(len(csv_tests), 4)
        runner = SparqlTestRunner()
        runner.args = SimpleNamespace(use_rasqal_compare=False)
        runner.setup_components()
        for config in csv_tests:
            with self.subTest(name=config.name):
                summary = runner.run_single_test_with_components(config)
                self.assertTrue(summary["is_success"], summary)

    def test_tsv_string_comparison(self):
        from sparql_test_framework.runners.result_comparer import ResultComparer

        comparer = ResultComparer()
        config = self.create_mock_test_config(
            result_file=Path("result.tsv"), test_type=None
        )
        suffix = "^^<http://www.w3.org/2001/XMLSchema#string>"
        escaped = r'"a\"b\\c\t\n"'
        for left, right, match in [
            ('"foo"', '"foo"' + suffix, True),
            ('""', '""' + suffix, True),
            (escaped, escaped + suffix, True),
            ('"foo"', '"Foo"' + suffix, False),
            ('"foo"', '"foo"@en', False),
            ('"1"', '"1"^^<http://www.w3.org/2001/XMLSchema#integer>', False),
            ('"_:a"' + suffix, "_:a", False),
            ("1.0e6", "1.0E6", False),
        ]:
            for actual, expected in [(left, right), (right, left)]:
                with self.subTest(actual=actual, expected=expected):
                    result = comparer.compare_results(
                        f"?x\n{actual}\n", f"?x\n{expected}\n", "bindings", config
                    )
                    self.assertEqual(result.is_match, match)
                    self.assertEqual(result.comparison_method, "tsv")

        config.result_file = Path("result.csv")
        result = comparer.compare_results(
            'x\n"""foo"""\n', f'x\n"""foo""{suffix}"\n', "bindings", config
        )
        self.assertEqual(result.comparison_method, "csv")
        self.assertFalse(result.is_match)

    def test_csv_result_comparison(self):
        runner = SparqlTestRunner()
        runner.args = SimpleNamespace(use_rasqal_compare=False)
        runner.setup_components()
        actual = 'x,y\r\n_:a,"one,two"\r\n_:b,_:a\r\n'
        result = QueryResult(actual, "bindings", format="csv")
        expected = 'x,y\n_:u,"one,two"\n_:v,_:u\n'
        with TemporaryDirectory() as directory:
            query = Path(directory) / "query.rq"
            path = query.with_suffix(".csv")
            config = TestConfig(
                "csv", query.as_uri(), query, TestResult.PASSED,
                test_type=TestType.CSV_RESULT_FORMAT_TEST.value, result_file=path,
            )
            for content, matches in [
                (expected, True),
                ("{garbage}", False),
                (expected.replace("x,y", "y,x"), False),
                (expected.replace("one,two", "wrong"), False),
                (expected + "_:v,_:u\n", False),
                (expected.replace("_:v,_:u", "_:u,_:v"), False),
                (expected.replace("_:v", "_:u"), False),
                (expected.replace("_:v,_:u", "_:v,_:w"), False),
            ]:
                with self.subTest(content=content):
                    path.write_text(content)
                    self.assertEqual(runner.query_executor._determine_result_format(config), "csv")
                    with patch.object(
                        QueryExecutor, "execute_query", return_value=result
                    ), self.captured_comparison_errors() as errors:
                        for summary in (
                            run_single_test(config, 0),
                            runner.run_single_test_with_components(config),
                        ):
                            self.assertEqual(summary["is_success"], matches, summary)
                    message = "Invalid CSV variable name: '{garbage}'"
                    self.assertEqual(errors, [message] * 2 if content == "{garbage}" else [])

    def test_construct_boolean_lexical_form(self):
        runner = SparqlTestRunner()
        runner.args = SimpleNamespace(use_rasqal_compare=False)
        runner.setup_components()
        with TemporaryDirectory() as directory:
            query = Path(directory) / "37.rq"
            expected = Path(directory) / "37-result.ttl"
            triple = '<urn:s> <urn:p> "1"^^<http://www.w3.org/2001/XMLSchema#boolean> .'
            query.write_text("CONSTRUCT { " + triple + " } WHERE {}")
            config = TestConfig(
                "boolean-construct", query.as_uri(), query, TestResult.PASSED,
                test_type=TestType.QUERY_EVALUATION_TEST.value, result_file=expected,
            )
            for graph, matches in [(triple, True), ("<urn:s> <urn:p> true .", False)]:
                with self.subTest(graph=graph):
                    expected.write_text(graph)
                    summary = runner.run_single_test_with_components(config)
                    self.assertEqual(summary["is_success"], matches, summary)

    def test_untyped_manifest_compares_solutions(self):
        prefix = f"@prefix rs: <{Namespaces.RS}> .\n"
        header = '[] a rs:ResultSet ; rs:resultVariable "x"'
        row = '[ rs:binding [ rs:variable "x" ; rs:value "a" ] ]'
        with TemporaryDirectory() as directory:
            root = Path(directory)
            manifest = root / "manifest.ttl"
            manifest.write_text(f"""
                @prefix mf: <{Namespaces.MF}> .
                @prefix qt: <{Namespaces.QT}> .
                <> a mf:Manifest ; mf:entries (
                  [ mf:name "legacy" ; mf:action [ qt:query <query.rq> ] ;
                    mf:result <expected.ttl> ]
                ) .
            """)
            (root / "query.rq").write_text("SELECT ?x WHERE {}")
            (root / "expected.ttl").write_text(
                prefix + header + " ; rs:solution " + row + " ."
            )
            config, = ManifestParser(manifest).get_tests(root)
            self.assertEqual(config.test_type, TestType.QUERY_EVALUATION_TEST.value)
            runner = SparqlTestRunner()
            runner.args = SimpleNamespace(use_rasqal_compare=False)
            runner.setup_components()
            for count in range(3):
                with self.subTest(count=count):
                    actual = prefix + header + (" ; rs:solution " + row) * count + " ."
                    self.assertEqual(runner.query_executor._count_bindings(actual, "turtle"), count)
                    result = QueryResult(actual, "bindings", format="turtle")
                    with patch.object(runner.query_executor, "execute_query", return_value=result):
                        summary = runner.run_single_test_with_components(config)
                    self.assertEqual(summary["is_success"], count == 1, summary)

    def test_binding_counts(self):
        executor = QueryExecutor()
        for fmt, content, count in [
            ("csv", 'x\n"line one\nline two"\n', 1),
            ("tsv", "?x\n", 0),
            ("srj", '{"results":{"bindings":[{},{}]}}', 2),
            ("xml", '<sparql xmlns="http://www.w3.org/2005/sparql-results#">'
             '<head/><results><result/><result/></results></sparql>', 2),
            ("turtle", f"@prefix rs: <{Namespaces.RS}> . [] a rs:ResultSet ; rs:solution [] .", 1),
        ]:
            with self.subTest(fmt=fmt):
                self.assertEqual(executor._count_bindings(content, fmt), count)

    def test_solution_indexes_control_order(self):
        header = f'@prefix rs: <{Namespaces.RS}> . [] a rs:ResultSet ; rs:resultVariable "x" ; rs:solution '
        first = '[ rs:binding [ rs:variable "x" ; rs:value "a" ] ]'
        second = first.replace('"a"', '"b"')
        actual = rdf_rows(header + second + ", " + first + " .")
        expected = header + first + ", " + second + " ."
        self.assertTrue(same_bindings(actual, rdf_rows(expected)))
        indexed = expected.replace("[ rs:binding", "[ rs:index 1 ; rs:binding", 1)
        indexed = indexed.replace("[ rs:binding", "[ rs:index 2 ; rs:binding")
        self.assertFalse(same_bindings(actual, rdf_rows(indexed)))

    def test_sparql_runner_initialization(self):
        """Test SparqlTestRunner can be initialized."""
        runner = SparqlTestRunner()
        self.assertIsNotNone(runner)

    def test_sparql_runner_can_be_imported(self):
        """Test that SparqlTestRunner can be imported successfully."""
        # This is a basic smoke test to ensure the class is accessible
        self.assertTrue(hasattr(SparqlTestRunner, "__init__"))

    def test_use_rasqal_compare_flag_exists(self):
        """Test that --use-rasqal-compare flag is added to argument parser."""
        runner = SparqlTestRunner()
        parser = runner.setup_argument_parser()

        # Test that the flag exists
        args = parser.parse_args(
            ["--manifest-file", "test.ttl", "--use-rasqal-compare"]
        )
        self.assertTrue(args.use_rasqal_compare)

        # Test that it defaults to False
        args = parser.parse_args(["--manifest-file", "test.ttl"])
        self.assertFalse(args.use_rasqal_compare)

    def test_use_rasqal_compare_flag_help_text(self):
        """Test that --use-rasqal-compare flag appears in help text."""
        runner = SparqlTestRunner()
        parser = runner.setup_argument_parser()

        # Capture help output
        help_output = io.StringIO()
        parser.print_help(file=help_output)
        help_text = help_output.getvalue()

        self.assertIn("--use-rasqal-compare", help_text)
        self.assertIn("Check for rasqal-compare", help_text)

    def test_use_rasqal_compare_flag_is_optional(self):
        """Test that --use-rasqal-compare flag is optional (no argument required)."""
        runner = SparqlTestRunner()
        parser = runner.setup_argument_parser()

        # Should not raise an error when flag is not provided
        args = parser.parse_args(["--manifest-file", "test.ttl"])
        self.assertFalse(args.use_rasqal_compare)

        # Should work when flag is provided
        args = parser.parse_args(
            ["--manifest-file", "test.ttl", "--use-rasqal-compare"]
        )
        self.assertTrue(args.use_rasqal_compare)


if __name__ == "__main__":
    unittest.main()
