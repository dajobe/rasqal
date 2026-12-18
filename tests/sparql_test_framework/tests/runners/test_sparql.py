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

import io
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
from sparql_test_framework.runners.sparql import run_single_test
from sparql_test_framework.manifest import ManifestParser
from sparql_test_framework.runners.query_executor import QueryExecutor, QueryResult
from sparql_test_framework.runners.rdf_results import rdf_rows, same_bindings
from sparql_test_framework.test_types import Namespaces, TestResult, TestType


class TestSparqlTestRunner(SparqlTestFrameworkTestBase):
    """Test the SparqlTestRunner class."""

    def test_csv_manifest_results(self):
        root = Path(__file__).resolve().parents[3] / "sparql/sparql11-test-suite/csv-tsv-res"
        configs = ManifestParser(root / "manifest.ttl").get_tests(root)
        csv_tests = [
            config for config in configs
            if config.test_type == TestType.CSV_RESULT_FORMAT_TEST.value
        ]
        self.assertEqual(len(csv_tests), 3)
        runner = SparqlTestRunner()
        runner.args = SimpleNamespace(use_rasqal_compare=False)
        runner.setup_components()
        for config in csv_tests:
            with self.subTest(name=config.name):
                summary = runner.run_single_test_with_components(config)
                self.assertTrue(summary["is_success"], summary)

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
                    with patch.object(QueryExecutor, "execute_query", return_value=result):
                        for summary in (
                            run_single_test(config, 0),
                            runner.run_single_test_with_components(config),
                        ):
                            self.assertEqual(summary["is_success"], matches, summary)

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
        self.assertIn("Use rasqal-compare utility", help_text)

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
