#!/usr/bin/env python3
"""
Unit tests for comparing RDF terms and query solutions.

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

import json
from pathlib import Path
import unittest

from test_base import SparqlTestFrameworkTestBase
from sparql_test_framework.runners.rdf_results import (
    XSD, equivalent, numeric_form, xml_boolean, xml_rows,
)
from sparql_test_framework.runners.result_comparer import ResultComparer
from sparql_test_framework.test_types import Namespaces

SRX = '<sparql xmlns="http://www.w3.org/2005/sparql-results#">{}</sparql>'


def srx(*terms):
    """Write solutions with one variable as SPARQL XML results."""
    rows = "".join(
        f'<result><binding name="x">{term}</binding></result>' for term in terms
    )
    return SRX.format(f'<head><variable name="x"/></head><results>{rows}</results>')


def srx_literal(text, datatype=None):
    attribute = f' datatype="{XSD}{datatype}"' if datatype else ""
    return f"<literal{attribute}>{text}</literal>"


def srj(*terms):
    """Write solutions with one variable as SPARQL JSON results."""
    bindings = [{"x": term} for term in terms]
    return json.dumps({"head": {"vars": ["x"]}, "results": {"bindings": bindings}})


def srj_literal(text, datatype=None):
    term = {"type": "literal", "value": text}
    return {**term, "datatype": XSD + datatype} if datatype else term


def result_set(*terms):
    """Write solutions with one variable as a DAWG result set."""
    solutions = "".join(
        f' ; rs:solution [ rs:binding [ rs:variable "x" ; rs:value {term} ] ]'
        for term in terms
    )
    return (
        f"@prefix rs: <{Namespaces.RS}> . [] a rs:ResultSet ; "
        f'rs:resultVariable "x"{solutions} .'
    )


def turtle_literal(text, datatype=None):
    return f'"{text}"^^<{XSD}{datatype}>' if datatype else f'"{text}"'


class TestTerms(SparqlTestFrameworkTestBase):
    """Test which literals are equal in the results of a test."""

    def test_numeric_form(self):
        for datatype, same, others in (
            ("integer", ["1", "+1", "01"], ["-1", "1.0", "one", " 1", ""]),
            ("unsignedByte", ["0", "-0", "00"], ["1"]),
            ("decimal", ["1.5", "01.50", "+1.5"], ["1.51", "1.5e0", "3/2"]),
            ("decimal", ["-.5", "-0.50"], [".5", "-.05"]),
            ("decimal", ["0", "-0.0", "+.0"], [".", ""]),
            ("decimal", ["2", "2.0", "2."], ["2.00000000000000000000000001"]),
            ("double", ["1e6", "1.0E6", "1000000", "1.0E+06"], ["1e7", "1_000_000"]),
            ("double", ["INF", "+INF"], ["-INF", "inf", "NaN"]),
            ("double", ["NaN"], ["nan", "INF"]),
            ("float", ["0.1", "1e-1", "0.10000000149"], ["0.2"]),
        ):
            forms = {numeric_form(text, XSD + datatype) for text in same}
            with self.subTest(datatype=datatype, same=same):
                self.assertEqual(len(forms), 1, forms)
            for text in others:
                with self.subTest(datatype=datatype, text=text):
                    self.assertNotIn(numeric_form(text, XSD + datatype), forms)
        # A number outside the range of its datatype is not valid
        huge = "9" * 5000
        for datatype, smallest, largest in (
            ("byte", -128, 127),
            ("unsignedByte", 0, 255),
            ("short", -2 ** 15, 2 ** 15 - 1),
            ("unsignedShort", 0, 2 ** 16 - 1),
            ("int", -2 ** 31, 2 ** 31 - 1),
            ("unsignedInt", 0, 2 ** 32 - 1),
            ("long", -2 ** 63, 2 ** 63 - 1),
            ("unsignedLong", 0, 2 ** 64 - 1),
            ("nonNegativeInteger", 0, None),
            ("positiveInteger", 1, None),
            ("nonPositiveInteger", None, 0),
            ("negativeInteger", None, -1),
            ("integer", None, None),
        ):
            def forms(number):
                sign, digits = ("-", number[1:]) if number[0] == "-" else ("", number)
                return {
                    numeric_form(sign + zeros + digits, XSD + datatype)
                    for zeros in ("", "0")
                }

            with self.subTest(datatype=datatype):
                for limit, step, sign in ((smallest, -1, "-"), (largest, 1, "")):
                    numbers = [(sign + huge, 1)] if limit is None else [
                        (str(limit), 1), (str(limit + step), 2), (sign + huge, 2)
                    ]
                    for number, count in numbers:
                        self.assertEqual(len(forms(number)), count, number[:30])
        # Only numbers have other forms
        for datatype in ("string", "boolean", "dateTime"):
            self.assertEqual(numeric_form("01", XSD + datatype), "01")

    def test_literals(self):
        """All result formats apart from CSV and TSV compare literals the same."""
        comparer = ResultComparer()
        for left, right, match in (
            (("a",), ("a", "string"), True),
            (("1",), ("1", "integer"), False),
            (("01", "integer"), ("1", "integer"), True),
            (("1", "integer"), ("1", "decimal"), False),
            (("1.0E6", "double"), ("1e6", "double"), True),
            (("1.0", "double"), ("1.0", "float"), False),
            # Casts to a string show the lexical form
            (("1.0E6", "string"), ("1e6", "string"), False),
            (("1",), ("true",), False),
            (("1", "boolean"), ("true", "boolean"), False),
            (("x", "integer"), ("x", "integer"), True),
            (("255", "unsignedByte"), ("0255", "unsignedByte"), True),
            (("256", "unsignedByte"), ("0256", "unsignedByte"), False),
            (("256", "unsignedByte"), ("256", "unsignedByte"), True),
        ):
            for suffix, document, term in (
                (".srx", srx, srx_literal),
                (".srj", srj, srj_literal),
                (".ttl", result_set, turtle_literal),
            ):
                config = self.create_mock_test_config(result_file=Path("result" + suffix))
                for some, other in ((left, right), (right, left)):
                    with self.subTest(some=some, other=other, suffix=suffix):
                        result = comparer.compare_results(
                            document(term(*some)), document(term(*other)),
                            "bindings", config,
                        )
                        self.assertIsNone(result.error_message)
                        self.assertEqual(result.is_match, match)

    def test_graph(self):
        """Triples whose numbers have the same value remain separate triples."""
        comparer = ResultComparer()
        config = self.create_mock_test_config(result_file=Path("result.ttl"))
        number = f"^^<{XSD}integer>"
        one, other = (f'<urn:a> <urn:b> "{n}"{number} .' for n in ("1", "01"))
        for actual, expected, match in (
            (one, other, True),
            (one + other, one + other, True),
            (one + other, one, False),
            (one, one + other, False),
            (one, '<urn:a> <urn:b> "1" .', False),
        ):
            with self.subTest(actual=actual, expected=expected):
                result = comparer.compare_results(actual, expected, "graph", config)
                self.assertIsNone(result.error_message)
                self.assertEqual(result.is_match, match)


    def test_empty_graph(self):
        """An empty file is a graph, except in RDF/XML."""
        comparer = ResultComparer()
        empty = f'<rdf:RDF xmlns:rdf="{Namespaces.RDF}"/>'
        for suffix, content, valid in (
            (".ttl", "", True),
            (".nt", "\n", True),
            (".rdf", empty, True),
            (".rdf", "", False),
            (".rdf", " \n", False),
        ):
            with self.subTest(suffix=suffix, content=content):
                config = self.create_mock_test_config(result_file=Path("result" + suffix))
                result = comparer.compare_results("", content, "graph", config)
                self.assertEqual(result.is_match, valid)
                self.assertEqual(result.error_message is None, valid)


class TestSolutions(SparqlTestFrameworkTestBase):
    """Test comparing numbers of solutions, and reading XML results."""

    def test_lax_cardinality(self):
        a, b, c = ("a",), ("b",), ("c",)
        for actual, lax, strict in (
            ([a, b], True, False),
            ([a, a, b], True, False),
            ([b, a, a, a], True, True),
            ([a, a, a, a, b], False, False),
            ([a, b, b], False, False),
            ([a, a, a], False, False),
            ([a, b, c], False, False),
            ([], False, False),
        ):
            with self.subTest(actual=actual):
                expected = [a, a, a, b]
                self.assertEqual(equivalent(actual, expected, lax=True), lax)
                self.assertEqual(equivalent(actual, expected), strict)

    def test_lax_cardinality_with_blank_nodes(self):
        expected = [("_:a", "1"), ("_:a", "1"), ("_:b", "1"), ("_:b", "2")]
        for actual, lax in (
            ([("_:x", "1"), ("_:y", "1"), ("_:y", "2")], True),
            ([("_:x", "1"), ("_:y", "2")], False),
            ([("_:x", "1"), ("_:y", "1"), ("_:y", "1"), ("_:x", "2")], True),
            ([("_:x", "1"), ("_:x", "1"), ("_:x", "2"), ("_:y", "1"), ("_:y", "1")],
             False),
        ):
            with self.subTest(actual=actual):
                self.assertEqual(equivalent(actual, expected, lax=True), lax)

    def test_lax_cardinality_in_order(self):
        """Duplicates can be absent, but the rest keep their order."""
        a, b, c = ("a",), ("b",), ("c",)
        for actual, expected, lax, strict in (
            ([b, a], [b, a, a], True, False),
            ([b, a, a], [b, a, a], True, True),
            ([a, b], [b, a, a], False, False),
            ([a, a, b], [b, a, a], False, False),
            ([a, b, c], [a, b, a, c], True, False),
            ([b, a, c], [a, b, a, c], True, False),
            ([a, c, b], [a, b, a, c], False, False),
            ([b], [b, a, a], False, False),
            ([("_:x",), a, ("_:y",)], [("_:1",), a, a, ("_:2",)], True, False),
            ([("_:x", "1"), ("_:y", "2")], [("_:x", "2"), ("_:y", "1")], False, False),
            ([("_:x", "1"), ("_:y", "2")], [("_:y", "1"), ("_:x", "2")], True, True),
            ([("_:x",), ("_:y",), ("_:x",)], [("_:1",), ("_:2",), ("_:2",)],
             False, False),
        ):
            with self.subTest(actual=actual, expected=expected):
                self.assertEqual(
                    equivalent(actual, expected, lax=True, ordered=True), lax
                )
                self.assertEqual(equivalent(actual, expected, ordered=True), strict)
        # Each row rules out most ways to map the nodes
        rows = [(f"_:{i:02}",) for i in range(40)]
        self.assertTrue(equivalent(rows, rows[::-1], ordered=True))

    def test_lax_cardinality_with_index(self):
        def indexed(*numbers):
            content = result_set(*numbers)
            for index in range(len(numbers), 0, -1):
                start, end = content.rsplit("rs:solution [ rs:b", 1)
                content = f"{start}rs:solution [ rs:index {index} ; rs:B{end}"
            return content.replace("rs:B", "rs:b")

        comparer = ResultComparer()
        config = self.create_mock_test_config(
            result_file=Path("result.ttl"), cardinality_mode="lax"
        )
        for actual, match in (((2, 1), True), ((1, 2), False), ((2, 1, 1), True)):
            with self.subTest(actual=actual):
                result = comparer.compare_results(
                    result_set(*actual), indexed(2, 1, 1), "bindings", config
                )
                self.assertIsNone(result.error_message)
                self.assertEqual(result.is_match, match)

    def test_cardinality_mode(self):
        comparer = ResultComparer()
        for suffix, document, term in (
            (".srx", srx, srx_literal),
            (".srj", srj, srj_literal),
            (".ttl", result_set, turtle_literal),
            (".csv", lambda *rows: "\n".join(("x", *rows)) + "\n", str),
        ):
            actual = document(term("a"))
            expected = document(term("a"), term("a"))
            for mode, match in (("lax", True), ("strict", False)):
                with self.subTest(suffix=suffix, mode=mode):
                    config = self.create_mock_test_config(
                        result_file=Path("result" + suffix), cardinality_mode=mode
                    )
                    result = comparer.compare_results(
                        actual, expected, "bindings", config
                    )
                    self.assertIsNone(result.error_message)
                    self.assertEqual(result.is_match, match)
                    result = comparer.compare_results(
                        expected, actual, "bindings", config
                    )
                    self.assertFalse(result.is_match)

    def test_xml_rows(self):
        content = srx(
            "<uri> http://example.org/ </uri>", "<bnode>b</bnode>", "<unbound/>",
            '<literal xml:lang="EN"> a\n b </literal>',
        )
        self.assertEqual(
            xml_rows(content),
            (
                {"x"},
                [("x", "<http://example.org/>"), ("x", "_:b"), (), ("x", '" a\n b "@en')],
                False,
            ),
        )
        for content in (
            "text",
            SRX.format(""),
            SRX.format("<head/>"),
            SRX.format("<head/><results/><boolean>true</boolean>"),
            srx("<other/>"),
            srx(""),
            srx("<literal>one<extra/></literal>"),
            srx("<uri>urn:a<uri>urn:b</uri></uri>"),
            srx("<bnode>a<extra/></bnode>"),
            srx("<literal>one</literal>two"),
            srx("two<literal>one</literal>"),
            srx("one"),
            srx("<unbound><literal>one</literal></unbound>"),
            SRX.format("<head/><results><extra/></results>"),
            SRX.format("<head/><results><result><extra/></result></results>"),
        ):
            with self.subTest(content=content):
                self.assertRaises(ValueError, xml_rows, content)

    def test_xml_boolean(self):
        for text, value in (("true", True), (" false\n", False), ("1", True)):
            content = SRX.format(f"<head/><boolean>{text}</boolean>")
            self.assertIs(xml_boolean(content), value)
        for content in ("<boolean>yes</boolean>", "<boolean/>", "<results/>"):
            with self.subTest(content=content):
                self.assertRaises(
                    ValueError, xml_boolean, SRX.format("<head/>" + content)
                )


if __name__ == "__main__":
    unittest.main()
