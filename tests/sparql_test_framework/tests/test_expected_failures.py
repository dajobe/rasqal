#!/usr/bin/env python3
"""
Unit tests for the lists of expected failures.

Copyright (C) 2027, David Beckett https://www.dajobe.org/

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

import contextlib
import io
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch

from test_base import SparqlTestFrameworkTestBase
from sparql_test_framework.expected_failures import ExpectedFailures
from sparql_test_framework.runners import SparqlTestRunner
from sparql_test_framework.test_types import (
    EXIT_COMPARISON_ERROR, EXIT_FAILURE, EXIT_SUCCESS,
)

BASE = "http://example.org/tests/"


class TestExpectedFailures(SparqlTestFrameworkTestBase):
    """Test reading a list and applying it to the results of a suite."""

    def setUp(self):
        super().setUp()
        directory = TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.path = Path(directory.name) / "expected-failures.txt"

    def read(self, *lines):
        """Read a list with these lines."""
        self.path.write_text("\n".join(lines) + "\n", encoding="utf-8")
        return ExpectedFailures(self.path)

    @staticmethod
    def result(name, result, **details):
        """Make the summary of a test."""
        return {
            "name": name, "uri": BASE + name, "result": result,
            "is_success": result == "passed", **details,
        }

    def test_read(self):
        entries = self.read(
            "# A comment",
            "",
            f"base {BASE}a/",
            "fail manifest#one  first  reason",
            f"base {BASE}",
            "  either b#two second # reason",
            "fail http://example.com/#three third",
        ).entries
        self.assertEqual(
            {uri: tuple(entry) for uri, entry in entries.items()},
            {
                BASE + "a/manifest#one": (4, False, "first  reason"),
                BASE + "b#two": (6, True, "second # reason"),
                "http://example.com/#three": (7, False, "third"),
            },
        )

    def test_invalid_lines(self):
        for lines, number in (
            (["fail one"], 1),
            (["", "either"], 2),
            (["base"], 1),
            ([f"base {BASE} extra"], 1),
            (["pass one reason"], 1),
            (["FAIL one reason"], 1),
            (["fail one reason", "either one other"], 2),
        ):
            with self.subTest(lines=lines):
                with self.assertRaisesRegex(ValueError, f"failures.txt:{number}: "):
                    self.read(*lines)

    def test_apply(self):
        expected = self.read(
            f"base {BASE}",
            "fail bad reason 1",
            "fail fixed reason 2",
            "either depends-pass reason 3",
            "either depends-fail reason 4",
        )
        results = [
            self.result("good", "passed"),
            self.result("new", "failed"),
            self.result("bad", "failed"),
            self.result("fixed", "passed"),
            self.result("depends-pass", "passed"),
            self.result("depends-fail", "failed"),
        ]
        self.assertEqual(expected.apply(results), [])
        self.assertEqual(
            {r["name"]: (r["result"], r["is_success"]) for r in results},
            {
                "good": ("passed", True),
                "new": ("failed", False),
                "bad": ("xfailed", True),
                "fixed": ("failed", False),
                "depends-pass": ("passed", True),
                "depends-fail": ("xfailed", True),
            },
        )
        self.assertEqual(results[2]["detail_message"], "reason 1")
        self.assertIn(f"remove it from {self.path}:3", results[3]["stderr"])

    def test_only_a_real_result_can_be_expected(self):
        """A crash or an unreadable result is never an expected failure."""
        for word in ("fail", "either"):
            for problem in ("abnormal", "comparison_error"):
                with self.subTest(word=word, problem=problem):
                    expected = self.read(f"base {BASE}", f"{word} bad reason")
                    results = [self.result("bad", "failed", **{problem: True})]
                    self.assertEqual(expected.apply(results), [])
                    self.assertEqual(results[0]["result"], "failed")
                    self.assertFalse(results[0]["is_success"])

    def test_tests_with_the_same_uri(self):
        """Every result of a listed test is checked."""
        for word, outcomes, results in (
            ("fail", ("failed", "passed"), ["xfailed", "failed"]),
            ("fail", ("passed", "failed"), ["failed", "xfailed"]),
            ("fail", ("failed", "failed"), ["xfailed", "xfailed"]),
            ("either", ("failed", "passed"), ["xfailed", "passed"]),
        ):
            with self.subTest(word=word, outcomes=outcomes):
                expected = self.read(f"base {BASE}", f"{word} twice reason")
                found = [self.result("twice", outcome) for outcome in outcomes]
                self.assertEqual(expected.apply(found), [])
                self.assertEqual([r["result"] for r in found], results)

    def test_entries_without_a_result(self):
        expected = self.read(
            f"base {BASE}", "fail skipped reason", "either missing reason"
        )
        results = [self.result("skipped", "skipped")]
        skipped, missing = expected.apply(results)
        self.assertIn(f"{self.path}:2: {BASE}skipped is skipped", skipped)
        self.assertIn(f"{self.path}:3: no test has the URI {BASE}missing", missing)
        self.assertEqual(results[0]["result"], "skipped")

        # Only some of the tests were run
        self.assertEqual(expected.apply([], all_tests=False), [])

    def run_main(self, results, *options):
        """Run the command on a suite with these results."""
        with patch.object(
            SparqlTestRunner, "run_test_suite_with_components", return_value=results
        ), patch(
            "sys.argv", ["run-sparql-tests", "-q", "-s", ".", "-m", "manifest", *options]
        ), contextlib.redirect_stdout(io.StringIO()) as output, \
                contextlib.redirect_stderr(io.StringIO()):
            status = SparqlTestRunner().main()
        return status, output.getvalue()

    def test_command(self):
        option = ("--expected-failures", str(self.path))
        entry = "fail bad reason"
        for lines, name, outcome, details, status, message in (
            ([entry], "bad", "failed", {}, EXIT_SUCCESS, "XFailed: 1"),
            ([entry], "bad", "passed", {}, EXIT_FAILURE, "remove it from"),
            ([entry], "new", "failed", {}, EXIT_FAILURE, "Failed: 1"),
            ([entry], "good", "passed", {}, EXIT_FAILURE, "no test has the URI"),
            ([entry], "bad", "skipped", {"detail_message": "no"},
             EXIT_FAILURE, "is skipped"),
            ([entry], "bad", "failed", {"comparison_error": True},
             EXIT_COMPARISON_ERROR, "Failed: 1"),
            ([], "good", "passed", {}, EXIT_SUCCESS, "Passed: 1"),
            ([], "other", "skipped", {"detail_message": "it needs a server"},
             EXIT_SUCCESS, "1 because it needs a server"),
        ):
            with self.subTest(lines=lines, name=name, outcome=outcome):
                self.read(f"base {BASE}", *lines)
                code, output = self.run_main(
                    [self.result(name, outcome, **details)], *option
                )
                self.assertEqual(code, status)
                self.assertIn(message, output)

    def test_command_test_case(self):
        """With --test-case the other entries do not matter."""
        self.read(f"base {BASE}", "fail bad reason", "fail other reason")
        option = ("--expected-failures", str(self.path), "--test-case", "bad")
        code, _ = self.run_main([self.result("bad", "failed")], *option)
        self.assertEqual(code, EXIT_SUCCESS)
        code, output = self.run_main([], *option)
        self.assertEqual(code, EXIT_FAILURE)
        self.assertIn("No test matches 'bad'", output)

    def test_command_with_bad_list(self):
        logger = "sparql_test_framework.runners.sparql"
        for content in (None, "fail one\n"):
            with self.subTest(content=content):
                if content:
                    self.path.write_text(content)
                with self.assertLogs(logger, "ERROR") as logs:
                    code, _ = self.run_main([], "--expected-failures", str(self.path))
                self.assertNotIn(code, (EXIT_SUCCESS, None))
                self.assertIn(str(self.path), logs.output[0])


if __name__ == "__main__":
    unittest.main()
