#!/usr/bin/env python3
"""
Unit tests for running the queries of tests with roqet.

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
import os
from pathlib import Path
from tempfile import TemporaryDirectory
from types import SimpleNamespace
import unittest
from unittest.mock import patch

from test_base import SparqlTestFrameworkTestBase
from sparql_test_framework.manifest import ManifestParser
from sparql_test_framework.runners import SparqlTestRunner
from sparql_test_framework.runners.query_executor import (
    QueryType, dataset_graphs, query_words,
)
from sparql_test_framework.runners.orchestrator import (
    ResultParser, TestResultDeterminer,
)
from sparql_test_framework.runners.sparql import run_single_test
from sparql_test_framework.test_types import (
    EXIT_COMPARISON_ERROR, EXIT_FAILURE, EXIT_SUCCESS, TestResult, TestType,
)

PREFIXES = """\
@prefix mf: <http://www.w3.org/2001/sw/DataAccess/tests/test-manifest#> .
@prefix qt: <http://www.w3.org/2001/sw/DataAccess/tests/test-query#> .
@prefix sd: <http://www.w3.org/ns/sparql-service-description#> .
@prefix sparql: <http://www.w3.org/ns/sparql#> .
"""
RUN_COMMAND = "sparql_test_framework.runners.query_executor.run_command"
NO_ROWS = """<sparql xmlns="http://www.w3.org/2005/sparql-results#">
<head/><results/></sparql>"""


class TestQueryType(unittest.TestCase):
    """Test finding the form of a query."""

    def test_form(self):
        for query, form in (
            ("SELECT * WHERE { ?s ?p ?o }", "select"),
            ("# ASK or CONSTRUCT\nselect ?ask {}", "select"),
            ("ASK { { SELECT ?x { ?x ?p 'CONSTRUCT' } } }", "ask"),
            ("PREFIX ask: <http://example.org/SELECT#> ask {}", "ask"),
            ("PREFIX : <a#b> BASE <c> CONSTRUCT { ?s ?p ?o } {}", "construct"),
            ("PREFIX select:<a>\nDESCRIBE select:ask", "describe"),
            ("BASE<http://example.org/>ASK{}", "ask"),
            ("", None),
        ):
            with self.subTest(query=query):
                found = QueryType(query)
                self.assertEqual(
                    [name for name in ("select", "ask", "construct", "describe")
                     if getattr(found, "is_" + name)],
                    [form] if form else [],
                )

    def test_dataset(self):
        for query, dataset in (
            ("SELECT * FROM <a.ttl> { ?s ?p ?o }", True),
            ("ASK from named <a.ttl> {}", True),
            ("PREFIX : <x#> ASK FROM :a {}", True),
            ("SELECT ?from { ?from :from <FROM> }", False),
            ("SELECT * { ?s ?p 'it''s FROM', \"\"\"a \" FROM\"\"\" } # FROM", False),
            ("SELECT * { ?s from:a from: ; :a.from 'FROM'@from }", False),
            ("SELECT * { FILTER(?a<?b && ?c>?d) } # <", False),
        ):
            with self.subTest(query=query):
                self.assertEqual(QueryType(query).has_dataset, dataset)

    def test_words(self):
        self.assertEqual(
            query_words("ASK { FILTER(?a<?b || STR(<x>) = 'y\\'z') } LIMIT 10"),
            ["ASK", "FILTER", "STR", "LIMIT", "10"],
        )

    def test_dataset_graphs(self):
        for query, graphs in (
            ("ASK {}", []),
            ("ASK FROM <a.trig> {}", ["file:///t/a.trig"]),
            ("ASK from # NAMED\n <#g> {}", ["file:///t/q.rq#g"]),
            ("ASK FROM <urn:g> FROM NAMED <b> { ?s <c> 'd' }",
             ["urn:g", "file:///t/b"]),
            ("PREFIX : <d/> PREFIX E: <urn:> PREFIX e: <urn:e:> "
             "ASK FROM :a\\,b FROM NAMED e:f FROM E: { ?s e:g E:h }",
             ["file:///t/d/a,b", "urn:e:f", "urn:"]),
            ("PREFIX d\u00b7: <./> ASK FROM d\u00b7:col\u00b7l.ttl "
             "FROM d\u00b7:cafe\u0301 FROM d\u00b7:a\u200cb.ttl {}",
             ["file:///t/col\u00b7l.ttl", "file:///t/cafe\u0301",
              "file:///t/a\u200cb.ttl"]),
            ("BASE <http://example.org/a/> BASE <b/> PREFIX c: <c#> "
             "ASK FROM <x> FROM c:y {}",
             ["http://example.org/a/b/x",
              "http://example.org/a/b/c#y"]),
        ):
            with self.subTest(query=query):
                self.assertEqual(dataset_graphs(query, "file:///t/q.rq"), graphs)


class TestRunningQueries(SparqlTestFrameworkTestBase):
    """Test the results of single tests that roqet runs."""

    def setUp(self):
        super().setUp()
        directory = TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.directory = Path(directory.name).resolve()

    def write(self, name, content):
        path = self.directory / name
        path.write_text(content, encoding="utf-8")
        return path

    def config(self, query, **kwargs):
        kwargs.setdefault("test_file", self.write("query.rq", query))
        kwargs.setdefault("result_file", self.write("default.csv", "x\n"))
        return self.create_mock_test_config(**kwargs)

    def test_syntax(self):
        """A negative syntax test passes only when roqet refuses the query."""
        good, bad = "SELECT * WHERE { ?s ?p ?o }", "SELECT * WHERE { ?s ?p }"
        for query, expect, result in (
            (good, TestResult.PASSED, "passed"),
            (bad, TestResult.PASSED, "failed"),
            (good, TestResult.FAILED, "failed"),
            (bad, TestResult.FAILED, "passed"),
        ):
            with self.subTest(query=query, expect=expect):
                kind = (
                    TestType.POSITIVE_SYNTAX_TEST if expect == TestResult.PASSED
                    else TestType.NEGATIVE_SYNTAX_TEST
                )
                config = self.config(
                    query, expect=expect, execute=False, test_type=kind.value
                )
                summary = run_single_test(config, 0)
                self.assertEqual(summary["result"], result, summary)
                self.assertEqual(summary["is_success"], result == "passed")
                self.assertEqual(bool(summary["stderr"]), result == "failed")
                self.assertFalse(summary.get("abnormal"))

    def test_abnormal_exit(self):
        """A crash is not the refusal that a negative test looks for."""
        for execute in (False, True):
            for status, errors, abnormal in (
                (EXIT_FAILURE, "roqet: Parsing query 'SELECT *\n{}' failed\n", False),
                (EXIT_FAILURE, "roqet: Parsing query 'SELECT...' (99 bytes) failed\n",
                 False),
                (EXIT_FAILURE, "roqet: Parsing query '# runtime error: a\nSELECT' "
                 "failed\n", False),
                (EXIT_FAILURE, "roqet: Parsing query '# 'a' failed\n"
                 "# runtime error: b\nSELECT {' failed\n", False),
                (EXIT_FAILURE, "roqet: Parsing query 'SELECT' failed\n"
                 "a.c:1:2: runtime error: signed overflow", True),
                (EXIT_FAILURE, "==1==ERROR: AddressSanitizer: SEGV", True),
                (EXIT_FAILURE, "a.c:1:2: runtime error: signed overflow", True),
                (-11, "", True),
                (134, "", True),
                (EXIT_SUCCESS, "==1==ERROR: LeakSanitizer: detected leaks", True),
            ):
                with self.subTest(execute=execute, status=status, errors=errors):
                    config = self.config(
                        "SELECT * {}", execute=execute, expect=TestResult.FAILED,
                        test_type=TestType.NEGATIVE_SYNTAX_TEST.value,
                    )
                    with patch(RUN_COMMAND, return_value=(status, "", errors)):
                        summary = run_single_test(config, 0)
                    self.assertEqual(bool(summary.get("abnormal")), abnormal)
                    passes = not execute and not abnormal
                    self.assertEqual(summary["is_success"], passes, summary)

    def test_only_the_parser_refuses(self):
        """roqet has the same status when it cannot read the query."""
        for expect, errors in (
            (TestResult.FAILED, "roqet: Resolving URI failed\nroqet: Error\n"),
            (TestResult.PASSED, "roqet: Resolving URI failed\nroqet: Error\n"),
            (TestResult.FAILED,
             "roqet: Parsing query input from disk\nroqet: Read failed\n"),
        ):
            with self.subTest(expect=expect, errors=errors):
                config = self.config(
                    "SELECT * {", execute=False, expect=expect,
                    test_type=TestType.NEGATIVE_SYNTAX_TEST.value,
                )
                with patch(RUN_COMMAND, return_value=(EXIT_FAILURE, "", errors)):
                    summary = run_single_test(config, 0)
                self.assertEqual(summary["result"], "failed", summary)
                self.assertTrue(summary["abnormal"])

    def test_long_bad_query(self):
        """roqet prints the start of the query, which can end in a character."""
        for start in range(4):
            with self.subTest(start=start):
                config = self.config(
                    "#" * start + "\U0001F600" * 200 + "\nSELECT {", execute=False,
                    expect=TestResult.FAILED,
                    test_type=TestType.NEGATIVE_SYNTAX_TEST.value,
                )
                summary = run_single_test(config, 0)
                self.assertTrue(summary["is_success"], summary)
                summary["stderr"].encode("utf-8")

    def test_unreadable_query(self):
        config = self.config(
            "SELECT * {", execute=False, expect=TestResult.FAILED,
            test_type=TestType.NEGATIVE_SYNTAX_TEST.value,
        )
        config.test_file.chmod(0)
        if os.access(config.test_file, os.R_OK):
            self.skipTest("this user can read any file")
        summary = run_single_test(config, 0)
        self.assertEqual(summary["result"], "failed", summary)
        self.assertTrue(summary["abnormal"])

    def test_only_a_failed_query_is_a_result(self):
        """Output that cannot be read is not the failure of a query."""
        srx, csv, rdf, yes, xml = (
            self.write(name, content) for name, content in (
                ("expected.srx", NO_ROWS), ("expected.csv", "x\n"),
                ("expected.ttl", "<urn:s> <urn:p> 1 ."),
                ("yes.srx", NO_ROWS.replace("<results/>", "<boolean>true</boolean>")),
                ("yes.xml", """<a:sparql xmlns:a="http://www.w3.org/2005/sparql-results#">
                 <a:head/><a:boolean>true</a:boolean></a:sparql>"""),
            )
        )
        error = "roqet: Query execution failed"
        for query, result_file, status, output, abnormal in (
            ("SELECT * {}", srx, EXIT_SUCCESS, "<broken", True),
            ("SELECT * {}", rdf, EXIT_SUCCESS, "<broken", True),
            ("ASK {}", srx, EXIT_SUCCESS, "", True),
            ("CONSTRUCT {} {}", rdf, EXIT_SUCCESS, "<broken", True),
            ("SELECT * {}", srx, EXIT_FAILURE, "", False),
            ("SELECT * {}", csv, EXIT_FAILURE, "", False),
            ("ASK {}", yes, EXIT_FAILURE, "", False),
            ("ASK {}", xml, EXIT_FAILURE, "", False),
            ("CONSTRUCT {} {}", rdf, EXIT_FAILURE, "", False),
        ):
            with self.subTest(query=query, result_file=result_file, status=status):
                config = self.config(query, result_file=result_file)
                run = patch(RUN_COMMAND, return_value=(status, output, error))
                with run:
                    summary = run_single_test(config, 0)
                self.assertEqual(summary["result"], "failed")
                self.assertEqual(summary["abnormal"], abnormal, summary)

    def test_malformed_expected_result(self):
        """A failed query does not hide that the expected result is wrong."""
        select, ask, graph = "SELECT * {}", "ASK {}", "CONSTRUCT WHERE {}"
        for query, suffix, content in (
            (select, ".srx", "<broken"), (select, ".srx", "<sparql/>"),
            (select, ".srj", "{"), (select, ".srj", "{}"), (select, ".csv", ""),
            (select, ".tsv", "x\n"), (select, ".ttl", "<urn:s>"), (select, ".rdf", ""),
            (select, ".ttl", "<urn:s> <urn:p> 1 ."), (select, ".xml", "<?xml ?>"),
            (ask, ".srx", NO_ROWS), (graph, ".ttl", "<urn:s>"),
        ):
            with self.subTest(query=query, suffix=suffix, content=content):
                path = self.write("expected" + suffix, content)
                config = self.config(query, result_file=path)
                with patch(RUN_COMMAND, return_value=(EXIT_FAILURE, "", "")):
                    summary = run_single_test(config, 0)
                self.assertEqual(summary["result"], "failed")
                self.assertTrue(summary.get("comparison_error"), summary)

    def test_missing_expected_result(self):
        """A failed query does not hide that there is no expected result."""
        for result_file in (self.directory / "missing.srx", None):
            for status in (EXIT_SUCCESS, EXIT_FAILURE):
                with self.subTest(result_file=result_file, status=status):
                    config = self.config("SELECT * {}", result_file=result_file)
                    with patch(RUN_COMMAND, return_value=(status, "x\n", "")):
                        summary = run_single_test(config, 0)
                    self.assertEqual(summary["result"], "failed")
                    self.assertTrue(summary.get("comparison_error"), summary)

    def test_unknown_type_with_result(self):
        """The result of a test is compared even if its type is not known."""
        for name, content, result in (
            ("right.csv", "x\n1\n", "passed"),
            ("wrong.csv", "x\n2\n", "failed"),
            ("missing.csv", None, "failed"),
            (None, None, "passed"),
        ):
            with self.subTest(name=name):
                path = self.directory / name if name else None
                if content:
                    self.write(name, content)
                config = self.config(
                    "SELECT (1 AS ?x) {}", result_file=path,
                    test_type="http://example.org/UnknownTest",
                )
                summary = run_single_test(config, 0)
                self.assertEqual(summary["result"], result, summary)

    def test_missing_files(self):
        missing = self.directory / "missing"
        for kwargs in (
            {"test_file": missing, "execute": False, "expect": TestResult.FAILED},
            {"data_files": [missing]},
            {"named_data_files": [missing]},
        ):
            with self.subTest(kwargs=kwargs):
                summary = run_single_test(self.config("SELECT * {}", **kwargs), 0)
                self.assertEqual(summary["result"], "failed")
                self.assertTrue(summary["abnormal"])
                self.assertIn(str(missing), summary["stderr"])

    def test_dataset(self):
        """FROM and FROM NAMED choose the graphs, otherwise the manifest does."""
        one = self.write("one.ttl", "<urn:s> <urn:p> 1 .")
        two = self.write("two.ttl", "<urn:s> <urn:p> 2 .")
        for clause, pattern, expected in (
            ("", "?s ?p ?x", "1"),
            ("", "GRAPH ?g { ?s ?p ?x }", "2"),
            ("FROM <two.ttl>", "?s ?p ?x", "2"),
            ("FROM <two.ttl>", "GRAPH ?g { ?s ?p ?x }", ""),
            ("FROM NAMED <one.ttl>", "GRAPH ?g { ?s ?p ?x }", "1"),
            ("FROM NAMED <one.ttl>", "?s ?p ?x", ""),
        ):
            with self.subTest(clause=clause, pattern=pattern):
                # An empty result has no row
                results = f"x\n{expected}\n" if expected else "x\n"
                config = self.config(
                    f"SELECT ?x {clause} WHERE {{ {pattern} }}",
                    data_files=[one], named_data_files=[two],
                    result_file=self.write("result.csv", results),
                )
                summary = run_single_test(config, 0)
                self.assertTrue(summary["is_success"], summary)

    def test_unused_data(self):
        """A query with FROM does not need the data of the manifest."""
        self.write("used.ttl", "<urn:s> <urn:p> 1 .")
        config = self.config(
            "SELECT ?x FROM <used.ttl> { ?s ?p ?x }",
            data_files=[self.directory / "missing.ttl"],
            result_file=self.write("result.csv", "x\n1\n"),
        )
        summary = run_single_test(config, 0)
        self.assertTrue(summary["is_success"], summary)

    def test_trig_dataset(self):
        """Only a query that needs the graphs in a TriG file is skipped."""
        trig = self.write("data.trig", "<urn:s> <urn:p> 1 .")
        results = self.write("result.csv", "x\n1\n")
        for clause, result in (
            ("FROM <data.trig>", "passed"),
            ("FROM <data.trig> FROM NAMED <data.trig>", "passed"),
            ("FROM <missing.trig>", "failed"),
            ("FROM <missing.trig> FROM NAMED <urn:g>", "failed"),
            ("FROM <#g>", "skipped"),
            ("FROM NAMED <urn:g>", "skipped"),
            ("FROM <data.trig> FROM NAMED <urn:g>", "skipped"),
            ("FROM <urn:g>", "skipped"),
        ):
            with self.subTest(clause=clause):
                config = self.config(
                    f"SELECT ?x {clause} {{ ?s ?p ?x }}", data_files=[trig],
                    result_file=results,
                )
                summary = run_single_test(config, 0)
                self.assertEqual(summary["result"], result, summary)
                self.assertEqual(bool(summary.get("abnormal")), result == "failed")
                if result == "skipped":
                    self.assertIn("TriG", summary["detail_message"])

    def run_suite(self, *options):
        """Run the command on the manifest of the test."""
        runner = SparqlTestRunner()
        with patch("sys.argv", [
            "run-sparql-tests", "-s", str(self.directory),
            "-m", str(self.directory / "manifest.ttl"), *options,
        ]), contextlib.redirect_stdout(io.StringIO()) as output, self.assertLogs(
            "sparql_test_framework.runners.sparql", "INFO"
        ) as logs:
            status = runner.main()
        return status, output.getvalue(), logs.output

    def test_suite(self):
        """Every test of a manifest has a result, in order, for any number of jobs."""
        names = ["good", "bad", "update", "protocol", "store", "service", "remote",
                 "owl"]
        entries = " ".join(f"<#{name}>" for name in names)
        names_and_types = {
            "update": "mf:UpdateEvaluationTest",
            "protocol": "mf:ProtocolTest",
            "store": "mf:GraphStoreProtocolTest",
            "service": "mf:ServiceDescriptionTest",
        }
        query = "mf:action [ qt:query <query.rq> ] ; mf:result <result.csv>"
        manifest = f"""{PREFIXES}
<> a mf:Manifest ; mf:entries ( {entries} ) .
<#good> a mf:PositiveSyntaxTest11 ; mf:name "good" ; mf:action <query.rq> .
<#bad> a mf:NegativeSyntaxTest11 ; mf:name "bad" ; mf:action [ qt:query <bad.rq> ] .
<#remote> a mf:QueryEvaluationTest ; mf:name "remote" ;
  mf:feature sd:BasicFederatedQuery ; {query} .
<#owl> a mf:QueryEvaluationTest ; mf:name "owl" ; mf:result <result.csv> ;
  mf:action [ qt:query <query.rq> ; sparql:entailmentRegime <urn:owl> ] .
""" + "".join(
            f'<#{name}> a {kind} ; mf:name "{name}" ; mf:action [] .\n'
            for name, kind in names_and_types.items()
        )
        self.write("manifest.ttl", manifest)
        self.write("query.rq", "SELECT * {}")
        self.write("bad.rq", "SELECT {")

        parser = ManifestParser(self.directory / "manifest.ttl")
        self.assertEqual(
            [config.name for config in parser.get_tests(self.directory)], ["good", "bad"]
        )
        self.assertEqual(
            {config.name: config.skip_reason for config in parser.skipped_tests},
            {
                "update": "update evaluation is not supported",
                "protocol": "the SPARQL protocol is not supported",
                "store": "the graph store protocol is not supported",
                "service": "service descriptions are not supported",
                "remote": "it needs live SERVICE endpoints",
                "owl": "entailment is not supported",
            },
        )

        for jobs in ("1", "4"):
            with self.subTest(jobs=jobs):
                status, output, logs = self.run_suite("--jobs", jobs)
                self.assertEqual(status, EXIT_SUCCESS, output)
                self.assertIn("Total: 8\n  Passed: 2\n", output)
                self.assertIn("Skipped: 6\n", output)
                self.assertIn("1 because entailment is not supported", output)
                results = [line.split(":", 2)[2] for line in logs if "PED: " in line
                           or "SED: " in line]
                self.assertEqual(results[:2], ["✓ PASSED: good", "✓ PASSED: bad"])
                self.assertEqual(len(results), 8)

        status, output, _ = self.run_suite("--test-case", "update")
        self.assertEqual(status, EXIT_SUCCESS)
        self.assertIn("Total: 1\n  Passed: 0\n", output)

        # An accepted bad query must not pass
        self.write("bad.rq", "SELECT * {}")
        status, output, _ = self.run_suite()
        self.assertEqual(status, EXIT_FAILURE)
        self.assertIn("roqet accepted a query with bad syntax", output)

    def test_expected_failure_without_a_result(self):
        """A listed test that gives no result makes the run fail."""
        self.write("manifest.ttl", f"""{PREFIXES}
<> a mf:Manifest ; mf:entries ( <#one> ) .
<#one> a mf:QueryEvaluationTest ; mf:name "one" ;
  mf:action [ qt:query <query.rq> ] ; mf:result <result.srx> .
""")
        self.write("query.rq", "SELECT * {}")
        uri = (self.directory / "manifest.ttl").as_uri() + "#one"
        option = (
            "--expected-failures", str(self.write("list.txt", f"fail {uri} reason\n"))
        )
        for expected, status, output, code in (
            (NO_ROWS, EXIT_FAILURE, "", EXIT_SUCCESS),
            (NO_ROWS, EXIT_SUCCESS, "<broken", EXIT_FAILURE),
            ("<broken", EXIT_FAILURE, "", EXIT_COMPARISON_ERROR),
            (None, EXIT_FAILURE, "", EXIT_COMPARISON_ERROR),
        ):
            with self.subTest(expected=expected, status=status):
                if expected:
                    self.write("result.srx", expected)
                else:
                    (self.directory / "result.srx").unlink()
                with patch(RUN_COMMAND, return_value=(status, output, "")):
                    found, text, _ = self.run_suite(*option)
                self.assertEqual(found, code, text)

    def test_entry_without_action(self):
        """An entry that is not a test is an error, even if it is listed."""
        self.write("manifest.ttl", f"""{PREFIXES}
<> a mf:Manifest ; mf:entries ( <#none> <#update> <#typo> ) .
<#none> a mf:QueryEvaluationTest ; mf:name "none" ; mf:result <result.csv> .
<#update> a mf:UpdateEvaluationTest ; mf:name "update" .
""")
        uri = (self.directory / "manifest.ttl").as_uri()
        listed = self.write("list.txt", f"fail {uri}#none a\nfail {uri}#typo b\n")
        for options in ((), ("--expected-failures", str(listed))):
            with self.subTest(options=options), self.assertLogs(
                "sparql_test_framework.manifest", "WARNING"
            ) as logs:
                status, output, _ = self.run_suite(*options)
                self.assertEqual(status, EXIT_FAILURE, output)
                self.assertIn("Total: 3\n  Passed: 0\n  XFailed: 0\n", output)
                self.assertIn("Failed: 2\n  Skipped: 1\n", output)
                self.assertEqual(output.count("The test has no mf:action"), 2)
                self.assertEqual(len(logs.output), 2)

    def test_entries_beside_include(self):
        """A manifest can include others and have tests of its own."""
        for name, contents in (
            ("manifest.ttl", "mf:include ( <included.ttl> ) ; mf:entries ( <#own> )"),
            ("included.ttl", "mf:entries ( <#other> )"),
        ):
            self.write(name, f"""{PREFIXES}<> a mf:Manifest ; {contents} .
<#own> a mf:PositiveSyntaxTest11 ; mf:name "own" ; mf:action <bad.rq> .
<#other> a mf:PositiveSyntaxTest11 ; mf:name "other" ; mf:action <query.rq> .
""")
        self.write("query.rq", "SELECT * {}")
        self.write("bad.rq", "SELECT {")
        status, output, _ = self.run_suite()
        self.assertEqual(status, EXIT_FAILURE, output)
        self.assertIn("Total: 2\n  Passed: 1\n  XFailed: 0\n  Failed: 1\n", output)

    def test_missing_included_manifest(self):
        self.write(
            "manifest.ttl",
            f"{PREFIXES}<> a mf:Manifest ; mf:include ( <missing.ttl> ) .\n",
        )
        with self.assertLogs("sparql_test_framework.manifest", "WARNING"):
            status, _, logs = self.run_suite()
        self.assertNotEqual(status, EXIT_SUCCESS)
        self.assertIn("missing.ttl", logs[-1])


class TestOrchestratedResults(unittest.TestCase):
    """Test how run-test-suites understands run-sparql-tests."""

    def test_skipped(self):
        log = "INFO: - SKIPPED: a: update evaluation is not supported\n"
        parsed = ResultParser.parse_execution_result(
            EXIT_SUCCESS, log, "run-sparql-tests", "a", SimpleNamespace()
        )
        self.assertEqual(parsed["actual_run_status"], TestResult.SKIPPED)
        for expect in (TestResult.PASSED, TestResult.FAILED, TestResult.XFAILED):
            final = TestResultDeterminer.determine_final_result(
                dict(parsed), expect, parsed["actual_run_status"], {}
            )
            self.assertEqual(final["result"], "skipped")


if __name__ == "__main__":
    unittest.main()
