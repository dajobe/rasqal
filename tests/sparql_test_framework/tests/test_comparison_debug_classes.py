"""
Unit tests for comparison and debug classes: ResultComparer and DebugOutputManager.

This module tests the comparison and debug output management classes
that handle result comparison logic and debug output presentation.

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
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import Mock, patch, MagicMock

# Add the parent directory to the path for imports
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.dirname(__file__))))

from sparql_test_framework.runners.result_comparer import (
    ResultComparer,
    ComparisonResult,
)
from sparql_test_framework.runners.debug_output_manager import DebugOutputManager
from sparql_test_framework.config import TestConfig
from sparql_test_framework.runners.query_executor import QueryExecutor
from sparql_test_framework.test_types import Namespaces, TestResult, TestType
from sparql_test_framework.utils import find_tool


class TestComparisonResult(unittest.TestCase):
    """Test ComparisonResult class."""

    def test_comparison_result_creation(self):
        """Test ComparisonResult object creation."""
        result = ComparisonResult(
            is_match=True, diff_output="No differences", comparison_method="textual"
        )

        self.assertTrue(result.is_match)
        self.assertEqual(result.diff_output, "No differences")
        self.assertEqual(result.comparison_method, "textual")
        self.assertIsNone(result.error_message)

    def test_comparison_result_with_error(self):
        """Test ComparisonResult with error message."""
        result = ComparisonResult(
            is_match=False, error_message="Comparison failed", comparison_method="error"
        )

        self.assertFalse(result.is_match)
        self.assertEqual(result.error_message, "Comparison failed")
        self.assertEqual(result.comparison_method, "error")
        self.assertIsNone(result.diff_output)


class TestResultComparer(unittest.TestCase):
    """Test ResultComparer class."""

    def setUp(self):
        """Set up test fixtures."""
        self.comparer = ResultComparer(use_rasqal_compare=False)
        self.mock_config = Mock(spec=TestConfig)

        # Mock temp file creation
        self.temp_dir = tempfile.mkdtemp()
        self.mock_config.get_temp_file = Mock(
            side_effect=lambda name: Path(self.temp_dir) / f"{name}.tmp"
        )

    def tearDown(self):
        """Clean up test fixtures."""
        import shutil

        shutil.rmtree(self.temp_dir, ignore_errors=True)

    def test_srx_unbound_projection(self):
        """An omitted binding still has a column and preserves other values."""
        from sparql_test_framework.runners.xml_processor import (
            normalize_expected_variables,
        )

        template = (
            '<sparql xmlns="http://www.w3.org/2005/sparql-results#">'
            '<head><variable name="x"/><variable name="z"/></head>'
            '<results><result><binding name="x"><literal>one</literal></binding>'
            '{}</result></results></sparql>'
        )
        unbound = template.format('<binding name="z"><unbound/></binding>')
        omitted = template.format("")
        bound = template.format('<binding name="z"><literal>two</literal></binding>')
        missing = omitted.replace('<variable name="z"/>', "")

        for actual, expected, matches in (
            (unbound, omitted, True),
            (omitted, unbound, True),
            (unbound, omitted.replace("one", "two"), False),
            (unbound, bound, False),
            (bound, omitted, False),
            (unbound, missing, False),
        ):
            with self.subTest(actual=actual, expected=expected):
                normalized = normalize_expected_variables(expected, actual)
                result = self.comparer.compare_srx_results(
                    actual, normalized, self.mock_config
                )
                self.assertEqual(result.is_match, matches)

        # The legacy normalizer drops missing columns and can rewrite all
        # expected values as unbound. Check the strict comparator separately.
        all_unbound = unbound.replace("<literal>one</literal>", "<unbound/>")
        for actual, expected in ((missing, omitted), (all_unbound, bound)):
            result = self.comparer.compare_srx_results(
                actual, expected, self.mock_config
            )
            self.assertFalse(result.is_match)

    def test_srx_literal_language_tags(self):
        def document(value, language=None):
            attr = f' xml:lang="{language}"' if language else ""
            return (
                '<sparql xmlns="http://www.w3.org/2005/sparql-results#">'
                '<head><variable name="x"/></head>'
                '<results><result><binding name="x">'
                f'<literal{attr}>{value}</literal>'
                '</binding></result></results></sparql>'
            )

        self.mock_config.result_file = Path("result.srx")
        actual = document("Cat", "en-GB")
        for expected, matches in (
            (document("Cat", "EN-gb"), True),
            (document("cat", "en-GB"), False),
            (document("Cat", "en-US"), False),
            (document("Cat"), False),
        ):
            with self.subTest(expected=expected):
                result = self.comparer.compare_results(
                    actual, expected, "bindings", self.mock_config
                )
                self.assertIsNone(result.error_message)
                self.assertEqual(result.is_match, matches)

    def test_srx_blank_node_mapping(self):
        def document(rows, term="literal"):
            results = "".join(
                f'<result><binding name="x"><bnode>{node}</bnode></binding>'
                f'<binding name="y"><{term}>{value}</{term}></binding></result>'
                for node, value in rows
            )
            return (
                '<sparql xmlns="http://www.w3.org/2005/sparql-results#">'
                '<head><variable name="x"/><variable name="y"/></head>'
                f'<results>{results}</results></sparql>'
            )

        self.mock_config.result_file = Path("result.srx")
        shared = document([("a", 1), ("a", 2)])
        split = document([("b", 1), ("c", 2)])
        grouped = document([("a", 1), ("a", 2), ("b", 3)])
        regrouped = document([("c", 1), ("d", 2), ("d", 3)])
        cycle = document([("a", "b"), ("b", "a")], "bnode")
        loops = document([("c", "c"), ("d", "d")], "bnode")
        for actual, expected, matches in (
            (document([("z", 2), ("z", 1)]), shared, True),
            (document([("z", 1), ("a", 2)]), split, True),
            (split, shared, False),
            (shared, split, False),
            (regrouped, grouped, False),
            (cycle, loops, False),
            (document([("z", 1), ("z", 1)]), shared, False),
            (document([("z", 1)]), document([("a", 1), ("a", 1)]), False),
            (document([("z", 1), ("z", 1)]), document([("a", 1), ("a", 1)]), True),
        ):
            with self.subTest(actual=actual, expected=expected):
                result = self.comparer.compare_results(
                    actual, expected, "bindings", self.mock_config
                )
                self.assertIsNone(result.error_message)
                self.assertEqual(result.is_match, matches, result.error_message)

    def test_init_without_rasqal_compare(self):
        """Test initialization without rasqal-compare."""
        comparer = ResultComparer(use_rasqal_compare=False)
        self.assertFalse(comparer.use_rasqal_compare)
        self.assertIsNone(comparer.rasqal_compare_path)

    @patch("sparql_test_framework.runners.result_comparer.find_tool")
    def test_init_with_rasqal_compare_success(self, mock_find_tool):
        """Test initialization with rasqal-compare available."""
        mock_find_tool.return_value = "/usr/bin/rasqal-compare"

        comparer = ResultComparer(use_rasqal_compare=True)
        self.assertTrue(comparer.use_rasqal_compare)
        self.assertEqual(comparer.rasqal_compare_path, "/usr/bin/rasqal-compare")

    @patch("sparql_test_framework.runners.result_comparer.find_tool")
    def test_init_with_rasqal_compare_not_found(self, mock_find_tool):
        """Test initialization with rasqal-compare not found."""
        mock_find_tool.return_value = None

        with self.assertRaises(RuntimeError):
            ResultComparer(use_rasqal_compare=True)

    def test_compare_results_unknown_type(self):
        """Test comparison with unknown result type."""
        result = self.comparer.compare_results(
            "actual", "expected", "unknown", self.mock_config
        )

        self.assertFalse(result.is_match)
        self.assertEqual(result.comparison_method, "unknown")
        self.assertIn("Unknown result type", result.error_message)

    def test_ask_result_formats(self):
        # QueryExecutor always asks roqet for ASK results in SRJ.
        roqet = find_tool("roqet")
        self.assertIsNotNone(roqet)
        help_text = subprocess.check_output([roqet, "-h"], text=True)
        if "srj" not in help_text.split():
            self.skipTest("SRJ writer is disabled")
        root = Path(__file__).resolve().parents[2] / "sparql"
        functions = root / "sparql11-test-suite/functions"
        query = Path(self.temp_dir) / "ask.rq"
        config = TestConfig(
            "ask", query.as_uri(), query, TestResult.PASSED,
            test_type=TestType.QUERY_EVALUATION_TEST.value,
            result_file=query.with_suffix(".srj"),
        )
        executor = QueryExecutor()
        for actual in (True, False):
            # An inner SELECT must not switch ASK output to CSV.
            query.write_text(
                "ASK WHERE { { SELECT (1 AS ?n) WHERE {} } }"
                if actual else "ASK WHERE { FILTER(false) }"
            )
            result = executor.execute_query(config)
            self.assertIs(result.boolean_value, actual)
            for expected in (True, False):
                value = str(expected).lower()
                srj = query.with_suffix(".srj")
                srj.write_text('{"head":{},"boolean":' + value + '}')
                ttl = query.with_suffix(".ttl")
                ttl.write_text(
                    f"@prefix rs: <{Namespaces.RS}> . "
                    f"[] a rs:ResultSet ; rs:boolean {value} ."
                )
                for path in (
                    srj,
                    functions / ("in01.srx" if expected else "in02.srx"),
                    ttl,
                ):
                    with self.subTest(actual=actual, expected=path):
                        config.result_file = path
                        comparison = self.comparer.compare_results(
                            result.content, path.read_text(), result.result_type, config
                        )
                        self.assertIsNone(comparison.error_message)
                        self.assertEqual(comparison.is_match, actual == expected)
                        self.assertEqual(bool(comparison.diff_output), actual != expected)

    def test_malformed_ask_results(self):
        valid = '{"boolean":false}'
        xml = '<sparql xmlns="http://www.w3.org/2005/sparql-results#"><head/>'
        rdf = f"@prefix rs: <{Namespaces.RS}> . [] a rs:ResultSet"
        for actual, suffix, expected in (
            ("{", ".srj", valid),
            ('{"boolean":0}', ".srj", valid),
            (valid, ".srj", '{"boolean":"false"}'),
            (valid, ".srj", "{}"),
            (valid, ".srx", xml),
            (valid, ".srx", xml + "</sparql>"),
            (valid, ".srx", xml + "<boolean>maybe</boolean></sparql>"),
            (valid, ".ttl", rdf + " ."),
            (valid, ".ttl", rdf + ' ; rs:boolean "false" .'),
            (valid, ".ttl", rdf + " ; rs:boolean true, false ."),
        ):
            with self.subTest(actual=actual, expected=expected):
                self.mock_config.result_file = Path("result" + suffix)
                with self.assertLogs(self.comparer.logger, level="ERROR"):
                    result = self.comparer.compare_results(
                        actual, expected, "boolean", self.mock_config
                    )
                self.assertFalse(result.is_match)
                self.assertTrue(result.error_message)
                self.assertIsNone(result.diff_output)

    def test_compare_boolean_results_match(self):
        """Test boolean comparison with matching values."""
        result = self.comparer.compare_boolean_results(True, True)

        self.assertTrue(result.is_match)
        self.assertEqual(result.comparison_method, "boolean")
        self.assertIsNone(result.diff_output)

    def test_compare_boolean_results_mismatch(self):
        """Test boolean comparison with mismatched values."""
        result = self.comparer.compare_boolean_results(True, False)

        self.assertFalse(result.is_match)
        self.assertEqual(result.comparison_method, "boolean")
        self.assertIn("Expected: False, Got: True", result.diff_output)

    def test_graph_blank_node_bijection(self):
        expected = "_:a <urn:p> _:b . _:b <urn:p> _:a ."
        actual = "@prefix : <urn:> . _:x :p _:y . _:y :p _:x ."
        result = self.comparer.compare_graph_results(actual, expected, self.mock_config)
        self.assertTrue(result.is_match)

        actual = "_:x <urn:p> _:x . _:y <urn:p> _:y ."
        result = self.comparer.compare_graph_results(actual, expected, self.mock_config)
        self.assertFalse(result.is_match)
        self.assertIn("=== ACTUAL ===", result.diff_output)
        self.assertIn("=== EXPECTED ===", result.diff_output)

    def test_graph_duplicate_triples(self):
        triple = '<urn:s> <urn:p> "two words"@en .'
        result = self.comparer.compare_graph_results(
            triple + "\n" + triple, triple.replace("@en", "@EN"), self.mock_config
        )
        self.assertTrue(result.is_match)

    def test_compare_bindings_results_match(self):
        """Test bindings comparison with matching content."""
        actual = "s,p,o\n1,2,3\n4,5,6"
        expected = "s,p,o\n4,5,6\n1,2,3"

        result = self.comparer.compare_bindings_results(
            actual, expected, self.mock_config
        )

        self.assertTrue(result.is_match)
        self.assertEqual(result.comparison_method, "bindings")

    def test_compare_bindings_results_mismatch(self):
        """Test bindings comparison with mismatched content."""
        actual = "s,p,o\n1,2,3\n4,5,6"
        expected = "s,p,o\n1,2,3\n7,8,9"

        result = self.comparer.compare_bindings_results(
            actual, expected, self.mock_config
        )

        self.assertFalse(result.is_match)
        self.assertEqual(result.comparison_method, "bindings")
        self.assertIn("=== ACTUAL BINDINGS ===", result.diff_output)
        self.assertIn("=== EXPECTED BINDINGS ===", result.diff_output)

    def test_compare_srj_results_match(self):
        """Test SRJ comparison with matching content."""
        actual = '{"head": {"vars": ["s"]}, "results": {"bindings": [{"s": "1"}]}}'
        expected = '{"head": {"vars": ["s"]}, "results": {"bindings": [{"s": "1"}]}}'

        result = self.comparer.compare_srj_results(actual, expected, self.mock_config)

        self.assertTrue(result.is_match)
        self.assertEqual(result.comparison_method, "srj")

    def test_compare_srj_results_mismatch(self):
        """Test SRJ comparison with mismatched content."""
        actual = '{"head": {"vars": ["s"]}, "results": {"bindings": [{"s": "1"}]}}'
        expected = '{"head": {"vars": ["s"]}, "results": {"bindings": [{"s": "2"}]}}'

        result = self.comparer.compare_srj_results(actual, expected, self.mock_config)

        self.assertFalse(result.is_match)
        self.assertEqual(result.comparison_method, "srj")
        self.assertIn("=== ACTUAL SRJ ===", result.diff_output)
        self.assertIn("=== EXPECTED SRJ ===", result.diff_output)

    def test_normalize_bindings_content(self):
        """Test bindings content normalization."""
        content = "  s,p,o  \n\n  1,2,3  \n  4,5,6  "
        normalized = self.comparer._normalize_bindings_content(content)

        # Should be sorted and whitespace normalized
        expected = "1,2,3\n4,5,6\ns,p,o"
        self.assertEqual(normalized, expected)

    def test_json_literal_identity(self):
        self.mock_config.result_file = Path("expected.srj")
        self.mock_config.test_type = TestType.QUERY_EVALUATION_TEST.value
        xsd = "http://www.w3.org/2001/XMLSchema#"

        def result(value, metadata):
            term = {"type": "literal", "value": value, **metadata}
            return json.dumps({
                "head": {"vars": ["x"]},
                "results": {"bindings": [{"x": term}]},
            })

        en = {"xml:lang": "en"}
        integer = {"datatype": xsd + "integer"}
        for left, right, matches in [
            (result("cat", en), result("cat", {"xml:lang": "EN"}), True),
            (result("cat", {}), result("cat", {"datatype": xsd + "string"}), True),
            (result("cat", en), result("cat", {"xml:lang": "fr"}), False),
            (result("cat", en), result("cat", {}), False),
            (result("cat", en), result("Cat", en), False),
            (result("01", integer), result("1", integer), False),
            (result("1", integer), result("1", {"datatype": xsd + "decimal"}), False),
        ]:
            with self.subTest(left=left, right=right):
                comparison = self.comparer.compare_results(
                    left, right, "bindings", self.mock_config
                )
                self.assertIsNone(comparison.error_message)
                self.assertEqual(comparison.is_match, matches)

    def test_json_blank_nodes_and_multiplicity(self):
        row = '{"x":{"type":"bnode","value":"a"}}'
        data = '{"head":{"vars":["x"]},"results":{"bindings":[%s]}}'
        expected = data % (row + "," + row)
        for rows, matches in [
            (row, False),
            (row + "," + row.replace('"a"', '"b"'), False),
            ((row + "," + row).replace('"a"', '"b"'), True),
        ]:
            result = self.comparer.compare_srj_results(data % rows, expected, self.mock_config)
            self.assertEqual(result.is_match, matches)


class TestDebugOutputManager(unittest.TestCase):
    """Test DebugOutputManager class."""

    def setUp(self):
        """Set up test fixtures."""
        self.debug_manager = DebugOutputManager(debug_level=2)
        self.mock_config = Mock(spec=TestConfig)
        self.mock_config.query_file = Path("test.rq")
        self.mock_config.data_file = Path("test.ttl")
        self.mock_config.expected_result_file = Path("expected.ttl")
        self.mock_config.result_format = "ntriples"
        self.mock_config.debug_level = 2

    def test_init_with_debug_level(self):
        """Test initialization with debug level."""
        manager = DebugOutputManager(debug_level=3)
        self.assertEqual(manager.debug_level, 3)

    def test_set_debug_level(self):
        """Test setting debug level."""
        self.debug_manager.set_debug_level(1)
        self.assertEqual(self.debug_manager.debug_level, 1)

    def test_show_success_debug_info_level_0(self):
        """Test success debug info with level 0 (no output)."""
        manager = DebugOutputManager(debug_level=0)

        # Should not raise any exceptions
        manager.show_success_debug_info("test_name", "result", "graph")

    def test_show_success_debug_info_level_1(self):
        """Test success debug info with level 1."""
        manager = DebugOutputManager(debug_level=1)

        # Should not raise any exceptions
        manager.show_success_debug_info("test_name", "result", "graph")

    def test_show_success_debug_info_level_2(self):
        """Test success debug info with level 2."""
        manager = DebugOutputManager(debug_level=2)

        # Should not raise any exceptions
        manager.show_success_debug_info("test_name", "result", "graph")

    def test_show_failure_debug_info_level_0(self):
        """Test failure debug info with level 0 (no output)."""
        manager = DebugOutputManager(debug_level=0)

        # Should not raise any exceptions
        manager.show_failure_debug_info("test_name", "actual", "expected", "graph")

    def test_show_failure_debug_info_level_1(self):
        """Test failure debug info with level 1."""
        manager = DebugOutputManager(debug_level=1)

        # Should not raise any exceptions
        manager.show_failure_debug_info("test_name", "actual", "expected", "graph")

    def test_show_failure_debug_info_level_2(self):
        """Test failure debug info with level 2."""
        manager = DebugOutputManager(debug_level=2)

        # Should not raise any exceptions
        manager.show_failure_debug_info("test_name", "actual", "expected", "graph")

    def test_log_test_start_level_0(self):
        """Test test start logging with level 0 (no output)."""
        manager = DebugOutputManager(debug_level=0)

        # Should not raise any exceptions
        manager.log_test_start("test_name", "graph")

    def test_log_test_start_level_1(self):
        """Test test start logging with level 1."""
        manager = DebugOutputManager(debug_level=1)

        # Should not raise any exceptions
        manager.log_test_start("test_name", "graph")

    def test_log_test_end_level_0(self):
        """Test test end logging with level 0 (no output)."""
        manager = DebugOutputManager(debug_level=0)

        # Should not raise any exceptions
        manager.log_test_end("test_name", True)
        manager.log_test_end("test_name", False)

    def test_log_test_end_level_1(self):
        """Test test end logging with level 1."""
        manager = DebugOutputManager(debug_level=1)

        # Should not raise any exceptions
        manager.log_test_end("test_name", True)
        manager.log_test_end("test_name", False, 1.5)

    def test_log_configuration_info_level_1(self):
        """Test configuration logging with level 1 (no output)."""
        manager = DebugOutputManager(debug_level=1)

        # Should not raise any exceptions
        manager.log_configuration_info(self.mock_config)

    def test_log_configuration_info_level_2(self):
        """Test configuration logging with level 2."""
        manager = DebugOutputManager(debug_level=2)

        # Should not raise any exceptions
        manager.log_configuration_info(self.mock_config)

    def test_log_execution_details_level_2(self):
        """Test execution details logging with level 2 (no output)."""
        manager = DebugOutputManager(debug_level=2)

        # Should not raise any exceptions
        manager.log_execution_details(["roqet", "-q", "test.rq"], 0, "output", "error")

    def test_log_execution_details_level_3(self):
        """Test execution details logging with level 3."""
        manager = DebugOutputManager(debug_level=3)

        # Should not raise any exceptions
        manager.log_execution_details(["roqet", "-q", "test.rq"], 0, "output", "error")

    def test_show_summary_level_0(self):
        """Test summary display with level 0 (no output)."""
        manager = DebugOutputManager(debug_level=0)

        # Should not raise any exceptions
        manager.show_summary(10, 8, 2)

    def test_show_summary_level_1(self):
        """Test summary display with level 1."""
        manager = DebugOutputManager(debug_level=1)

        # Should not raise any exceptions
        manager.show_summary(10, 8, 2, 15.5)

    def test_generate_diff_for_debug_file_not_exists(self):
        """Test diff generation when files don't exist."""
        with tempfile.NamedTemporaryFile(mode="w", delete=False) as f:
            f.write("content")
            temp_file = f.name

        try:
            # Test with non-existent file
            diff_output = self.debug_manager.generate_diff_for_debug(
                Path("nonexistent"), Path(temp_file)
            )
            self.assertIn("does not exist", diff_output)

            diff_output = self.debug_manager.generate_diff_for_debug(
                Path(temp_file), Path("nonexistent")
            )
            self.assertIn("does not exist", diff_output)
        finally:
            os.unlink(temp_file)

    def test_generate_diff_for_debug_success(self):
        """Test successful diff generation."""
        with tempfile.NamedTemporaryFile(mode="w", delete=False) as f1:
            f1.write("actual content\nline 2")
            actual_file = f1.name

        with tempfile.NamedTemporaryFile(mode="w", delete=False) as f2:
            f2.write("expected content\nline 2")
            expected_file = f2.name

        try:
            diff_output = self.debug_manager.generate_diff_for_debug(
                Path(actual_file), Path(expected_file)
            )

            self.assertIn("=== FILE DIFF ===", diff_output)
            self.assertIn("Actual file: 2 lines", diff_output)
            self.assertIn("Expected file: 2 lines", diff_output)
            self.assertIn("--- ACTUAL (first few lines) ---", diff_output)
            self.assertIn("--- EXPECTED (first few lines) ---", diff_output)
        finally:
            os.unlink(actual_file)
            os.unlink(expected_file)

    def test_generate_simple_file_diff(self):
        """Test simple file diff generation."""
        actual = "line 1\nline 2\nline 3"
        expected = "line 1\nline 2\nline 4"

        diff_output = self.debug_manager._generate_simple_file_diff(actual, expected)

        self.assertIn("=== FILE DIFF ===", diff_output)
        self.assertIn("Actual file: 3 lines", diff_output)
        self.assertIn("Expected file: 3 lines", diff_output)
        self.assertIn("--- ACTUAL (first few lines) ---", diff_output)
        self.assertIn("--- EXPECTED (first few lines) ---", diff_output)
        self.assertIn("1: line 1", diff_output)
        self.assertIn("2: line 2", diff_output)
        self.assertIn("3: line 3", diff_output)


if __name__ == "__main__":
    unittest.main()
