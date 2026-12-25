#!/usr/bin/env python3
#
# test_service_protocol.py - SPARQL protocol tests using a loopback server
#
# Usage: test_service_protocol.py ROQET
#
# Runs ROQET against an HTTP server bound to an ephemeral port on the
# loopback interface, so no external network is needed.
#
# If the environment variable ROQET_WRAPPER is set, it is a command to run
# ROQET with.  'make check-service-valgrind' uses it to look for leaks.

"""Test 'roqet -p' and the SERVICE keyword against a local HTTP server."""

import http.server
import os
import shlex
import subprocess
import sys
import threading
import unittest
from urllib.parse import parse_qs, urlsplit

SELECT = "SELECT ?s WHERE { ?s ?p ?o }"

SRX = "application/sparql-results+xml"

SRX_HEAD = (
    '<sparql xmlns="http://www.w3.org/2005/sparql-results#">'
    '<head><variable name="s"/></head>'
)

SRX_ROWS = (
    SRX_HEAD + "<results>"
    '<result><binding name="s"><uri>http://example.org/1</uri></binding></result>'
    '<result><binding name="s"><literal>two</literal></binding></result>'
    "</results></sparql>"
)

# Larger than the reader's buffer, so the error follows some good rows
SRX_LARGE_PREFIX = (
    SRX_HEAD + "<results>"
    + '<result><binding name="s"><literal>row</literal></binding></result>' * 5000
)
# Put the incomplete closing tag across an XML reader buffer boundary.
SRX_LATE_TRUNCATED = SRX_LARGE_PREFIX.ljust(42 * 8192 - 2) + "</res"

TSV_ROWS = '?s\n<http://example.org/1>\n"two"\n'

TRIPLE = "<http://example.org/a> <http://example.org/p> <http://example.org/b> .\n"

RDFXML = (
    '<rdf:RDF xmlns:rdf="http://www.w3.org/1999/02/22-rdf-syntax-ns#"'
    ' xmlns:ex="http://example.org/ns#">'
    '<rdf:Description rdf:about="http://example.org/a">'
    "<ex:p>value</ex:p></rdf:Description></rdf:RDF>"
)

JSON_ROWS = (
    '{"head": {"vars": ["s"]}, "results": {"bindings": ['
    '{"s": {"type": "literal", "value": "two"}}]}}'
)

HTML = "<html><body>Sorry</body></html>"

# path: (HTTP status, Content-Type or None, body or redirect path)
RESPONSES = {
    "/rows": (200, SRX, SRX_ROWS),
    "/no-rows": (200, SRX, SRX_HEAD + "<results/></sparql>"),
    "/rows-xml": (200, "text/xml; charset=utf-8", SRX_ROWS),
    "/rows-untyped": (200, None, SRX_ROWS),
    "/rows-turtle": (200, "text/turtle", SRX_ROWS),
    "/redirect": (302, "text/html", "/rows"),
    "/redirect-html": (302, "text/html", "/rows-untyped"),
    "/redirect-csv": (302, "text/csv", "/rows-untyped"),
    "/empty-body": (200, SRX, ""),
    "/truncated": (200, SRX, SRX_ROWS[:-20]),
    "/truncated-untyped": (200, None, SRX_ROWS[:-20]),
    "/truncated-xml": (200, "Text/XML ; charset=utf-8", SRX_ROWS[:-20]),
    "/late-error": (200, SRX, SRX_LARGE_PREFIX + "<bad/></results></sparql>"),
    "/late-truncated": (200, SRX, SRX_LATE_TRUNCATED),
    "/large": (200, SRX, SRX_LARGE_PREFIX + "</results></sparql>"),
    "/turtle": (200, "text/turtle", TRIPLE),
    "/turtle-spaces": (200, "  Text/Turtle ; charset=utf-8", TRIPLE),
    "/turtle-tab": (200, "text/turtle\t;charset=utf-8", TRIPLE),
    "/rdfxml": (200, "application/rdf+xml", RDFXML),
    "/ntriples": (200, "application/n-triples", TRIPLE),
    "/html": (200, "text/html; charset=utf-8", HTML),
    "/json": (200, "application/sparql-results+json", JSON_ROWS),
    "/csv": (200, "text/csv", "s\r\nhttp://example.org/1\r\ntwo\r\n"),
    "/tsv": (200, "text/tab-separated-values", TSV_ROWS),
    "/forbidden": (403, "text/plain", "forbidden"),
}

GRAPH = "; an RDF graph was returned, as for a CONSTRUCT or DESCRIBE query"

# path: (content type in the message, end of the message,
#        whether the XML parser reports errors)
NOT_RESULTS = {
    "/turtle": ("text/turtle", GRAPH, True),
    "/turtle-spaces": ("Text/Turtle", GRAPH, True),
    "/turtle-tab": ("text/turtle", GRAPH, True),
    "/rdfxml": ("application/rdf+xml", GRAPH, False),
    "/ntriples": ("application/n-triples", GRAPH, True),
    "/html": ("text/html", "", False),
    "/json": ("application/sparql-results+json", "", True),
    "/csv": ("text/csv", "", True),
    "/tsv": ("text/tab-separated-values", "", True),
}


class Handler(http.server.BaseHTTPRequestHandler):
    """Return the canned response for a path and record the request."""

    def do_GET(self):
        request = urlsplit(self.path)
        path = request.path
        self.server.queries.extend(parse_qs(request.query).get("query", []))
        self.server.requests.append((path, self.headers.get_all("User-Agent")))
        status, content_type, body = RESPONSES[path]
        location = None
        if status == 302:
            location, body = body, ""
        data = body.encode("utf-8")
        self.send_response(status)
        if content_type is not None:
            self.send_header("Content-Type", content_type)
        if location is not None:
            self.send_header("Location", location)
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def log_message(self, format, *args):
        pass


class ServiceTest(unittest.TestCase):
    roqet = None
    wrapper = shlex.split(os.environ.get("ROQET_WRAPPER", ""))

    @classmethod
    def setUpClass(cls):
        cls.env = {
            name: value
            for name, value in os.environ.items()
            if not name.lower().endswith("_proxy")
        }
        cls.env["RASQAL_DEBUG_LEVEL"] = "0"

        cls.server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
        cls.server.requests = []
        cls.server.queries = []
        cls.thread = threading.Thread(target=cls.server.serve_forever)
        cls.thread.start()
        cls.addClassCleanup(cls.stop_server)

        cls.version = cls.run_roqet("--version").stdout.split()[0]
        # Raptor can be built without an HTTP client
        result = cls.protocol("/rows")
        if not cls.server.requests and "Not a file: URI" in result.stderr:
            raise unittest.SkipTest("Raptor has no HTTP support")

    @classmethod
    def stop_server(cls):
        cls.server.shutdown()
        cls.thread.join()
        cls.server.server_close()

    def setUp(self):
        self.server.requests.clear()
        self.server.queries.clear()

    @classmethod
    def run_roqet(cls, *args):
        return subprocess.run(
            [*cls.wrapper, cls.roqet, *args],
            stdin=subprocess.DEVNULL,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            encoding="utf-8",
            env=cls.env,
            timeout=120,
        )

    @classmethod
    def uri(cls, path):
        return "http://127.0.0.1:%d%s" % (cls.server.server_address[1], path)

    @classmethod
    def protocol(cls, path, limit=""):
        """Send a query with the roqet -p option."""
        return cls.run_roqet(
            "-q", "-W", "0", "-r", "tsv", "-p", cls.uri(path), "-e", SELECT + limit
        )

    @classmethod
    def service(cls, path, limit="", *, silent=False, variable=False):
        """Send a query with the SERVICE keyword."""
        endpoint = "<%s>" % cls.uri(path)
        values = ""
        if variable:
            values = "VALUES ?endpoint { %s }" % endpoint
            endpoint = "?endpoint"
        modifier = "SILENT " if silent else ""
        query = (
            f'SELECT ?local ?s WHERE {{ {values} BIND("local" AS ?local) '
            f"SERVICE {modifier}{endpoint} {{ ?s ?p ?o }} }}"
            if silent
            else f"SELECT ?s WHERE {{ {values} SERVICE {endpoint} {{ ?s ?p ?o }} }}"
        )
        # roqet can exit nonzero for a logged diagnostic after a successful
        # query. Ignore diagnostics here so SILENT tests check execution status.
        options = ["-E"] if silent else []
        return cls.run_roqet(
            *options, "-q", "-W", "0", "-r", "tsv", "-e", query + limit
        )

    def check_user_agent(self, result):
        """Check that one request was sent, with one User-Agent header."""
        self.assertEqual(result.stderr, "")
        self.assertEqual(result.returncode, 0)
        self.assertRegex(self.version, r"^[0-9]+\.[0-9]+\.[0-9]+")
        self.assertEqual(
            self.server.requests, [("/rows", ["rasqal/" + self.version])]
        )

    def test_protocol_user_agent(self):
        self.check_user_agent(self.protocol("/rows"))

    def test_service_user_agent(self):
        self.check_user_agent(self.service("/rows"))

    def test_service_expression_text(self):
        query = (
            f"SELECT ?s WHERE {{ SERVICE <{self.uri('/rows')}> {{ "
            'VALUES ?input { "Ab" } '
            'BIND(REPLACE(?input, "a", "x", "i") AS ?s) '
            'FILTER(sameTerm(?s, "xb") && STRSTARTS(?s, "x")) } }'
        )
        result = self.run_roqet("-q", "-W", "0", "-e", query)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(len(self.server.queries), 1)

        # Execute the actual text sent over HTTP with the local query engine.
        remote = self.run_roqet(
            "-q", "-W", "0", "-r", "tsv", "-e", self.server.queries[0]
        )
        self.assertEqual(remote.returncode, 0, remote.stderr)
        header, row = remote.stdout.splitlines()
        bindings = dict(zip(header.split("\t"), row.split("\t")))
        self.assertEqual(bindings["?s"], '"xb"')

    def test_numeric_literal_round_trip(self):
        xsd = "http://www.w3.org/2001/XMLSchema#"
        cases = [
            ("2147483647", "decimal"),
            ("+02147483648", "decimal"),
            ("-2147483648", "decimal"),
            ("-2147483649", "decimal"),
            ("2147483647", "integer"),
            ("+02147483648", "integer"),
            ("-2147483648", "integer"),
            ("-2147483649", "integer"),
            ("18446744073709551616", "integer"),
            ("+02147483648", "long"),
            ("-2147483649", "long"),
            ("18446744073709551615", "unsignedLong"),
        ]
        terms = [f'"{value}"^^<{xsd}{kind}>' for value, kind in cases]
        values = "VALUES ?s { " + " ".join(terms) + " }"
        local = "SELECT ?s WHERE { " + values + " }"
        written = self.run_roqet("-n", "-W", "0", "-d", "sparql", "-e", local)
        self.assertEqual(written.returncode, 0, written.stderr)

        endpoint = self.uri("/rows")
        service = f"SELECT ?s WHERE {{ SERVICE <{endpoint}> {{ {values} }} }}"
        result = self.run_roqet("-q", "-W", "0", "-e", service)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(len(self.server.queries), 1)

        expected = sorted(
            value if kind == "integer" else term
            for (value, kind), term in zip(cases, terms)
        )
        for query in (local, written.stdout, self.server.queries[0]):
            result = self.run_roqet("-q", "-W", "0", "-r", "tsv", "-e", query)
            self.assertEqual(result.returncode, 0, result.stderr)
            header, *rows = result.stdout.splitlines()
            self.assertEqual(header, "?s")
            self.assertEqual(sorted(rows), expected)

    def test_numeric_literal_arithmetic_and_comparison(self):
        query = (
            "PREFIX xsd: <http://www.w3.org/2001/XMLSchema#> "
            "SELECT ?ok WHERE { "
            'VALUES (?large ?decimal ?subtype) { '
            '(2147483648 "2147483648"^^xsd:decimal "2147483648"^^xsd:long) } '
            "FILTER(?large = ?decimal && ?large = ?subtype "
            "&& !sameTerm(?large, ?decimal) && !sameTerm(?large, ?subtype) "
            "&& sameTerm(?large, xsd:integer(?large)) "
            "&& sameTerm(?decimal, xsd:decimal(?large)) "
            "&& ?subtype > 2147483647 && -2147483649 < -2147483648 "
            "&& -2147483648 < 2147483647 "
            "&& ?large + 1 = 2147483649 && ?subtype - 1 = 2147483647 "
            "&& ?large * 2 = 4294967296 && ?decimal / 2 = 1073741824) "
            'BIND("ok" AS ?ok) }'
        )
        result = self.run_roqet("-q", "-W", "0", "-r", "tsv", "-e", query)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout, '?ok\n"ok"\n')

    def queries(self, path):
        """Get the results of requesting path in each way."""
        for query in (self.protocol, self.service):
            with self.subTest(path=path, query=query.__name__):
                yield query(path)

    def check_error(self, result, error, parser=False):
        """Check for one Rasqal error, after XML parser errors if expected.

        The number of parser errors for a document depends on the version
        of libxml2, so only check that there are some or none.
        """
        lines = result.stderr.splitlines()
        self.assertEqual(
            lines[-2:],
            ["roqet: Error -  - " + error, "roqet: Query execution failed"],
            result.stderr,
        )
        self.assertEqual(len(lines) > 2, parser, result.stderr)
        for line in lines[:-2]:
            self.assertRegex(line, "^roqet: Error - .*XML (parser|parsing) error")
        self.assertEqual(result.returncode, 1)

    def test_rows(self):
        """The rows are read whatever the content type is."""
        for path, rows in (
            ("/rows", TSV_ROWS),
            ("/no-rows", "?s\n"),
            ("/rows-xml", TSV_ROWS),
            ("/rows-untyped", TSV_ROWS),
            ("/rows-turtle", TSV_ROWS),
            ("/redirect", TSV_ROWS),
            ("/redirect-html", TSV_ROWS),
            ("/redirect-csv", TSV_ROWS),
        ):
            for result in self.queries(path):
                self.assertEqual(result.stderr, "")
                self.assertEqual(result.stdout, rows)
                self.assertEqual(result.returncode, 0)

    def test_not_results(self):
        for path, (content_type, end, parser) in NOT_RESULTS.items():
            error = (
                "Service <%s> returned content type %s, not SPARQL XML results%s"
                % (self.uri(path), content_type, end)
            )
            for result in self.queries(path):
                self.assertEqual(result.stdout, "")
                self.check_error(result, error, parser)

    def test_bad_xml(self):
        """The content type is not to blame when it is an XML one."""
        for path in ("/truncated", "/truncated-untyped", "/truncated-xml"):
            error = (
                "Failed to decode SPARQL XML results returned from service <%s>"
                % self.uri(path)
            )
            for result in self.queries(path):
                self.assertEqual(result.stdout, "")
                self.check_error(result, error, True)

    def test_empty_body(self):
        """The XML reader takes no content for no rows."""
        for result in self.queries("/empty-body"):
            self.assertEqual(result.stderr, "")
            self.assertEqual(result.returncode, 0)

    def test_limit(self):
        """SERVICE applies a local LIMIT while the server ignores it."""
        for limit, rows in (
            (" LIMIT 0", "?s\n"),
            (" LIMIT 1", "?s\n<http://example.org/1>\n"),
        ):
            for result, expected in (
                (self.protocol("/rows", limit), TSV_ROWS),
                (self.service("/rows", limit), rows),
            ):
                with self.subTest(limit=limit):
                    self.assertEqual(result.stderr, "")
                    self.assertEqual(result.stdout, expected)
                    self.assertEqual(result.returncode, 0)

    def test_late_error(self):
        """An early limit cannot expose a row from a failed response."""
        for path in ("/late-error", "/late-truncated"):
            for variable in (False, True):
                for limit in ("", " LIMIT 1"):
                    with self.subTest(
                        path=path, variable=variable, limit=limit, silent=False
                    ):
                        result = self.service(path, limit, variable=variable)
                        self.assertIn(result.stdout, ("", "?s\n"))
                        self.assertEqual(result.returncode, 1)
                        self.assertIn(
                            "Failed to decode SPARQL XML results", result.stderr
                        )
                    with self.subTest(
                        path=path, variable=variable, limit=limit, silent=True
                    ):
                        result = self.service(
                            path, limit, silent=True, variable=variable
                        )
                        self.assertEqual(result.stdout, '?local\t?s\n"local"\t\n')
                        self.assertEqual(result.returncode, 0, result.stderr)

        path = "/late-error"
        result = self.protocol(path)
        self.assertEqual(result.stdout, "")
        self.check_error(
            result,
            "Failed to read query results returned from service <%s>"
            % self.uri(path),
        )

    def test_large_response(self):
        for variable in (False, True):
            for limit, count in (("", 5000), (" LIMIT 0", 0), (" LIMIT 1", 1)):
                with self.subTest(variable=variable, limit=limit):
                    result = self.service("/large", limit, variable=variable)
                    self.assertEqual(result.returncode, 0, result.stderr)
                    self.assertEqual(result.stderr, "")
                    self.assertEqual(result.stdout, '?s\n' + '"row"\n' * count)

    def test_http_error(self):
        for result in self.queries("/forbidden"):
            lines = result.stderr.splitlines()
            self.assertEqual(result.stdout, "")
            self.assertEqual(len(lines), 3, result.stderr)
            self.assertIn("403", lines[0])
            self.assertIn("Failed to fetch retrieval URI", lines[1])
            self.assertEqual(lines[2], "roqet: Query execution failed")
            self.assertEqual(result.returncode, 1)


if __name__ == "__main__":
    if len(sys.argv) < 2:
        sys.exit("usage: test_service_protocol.py ROQET [UNITTEST-ARGS...]")
    ServiceTest.roqet = os.path.abspath(sys.argv.pop(1))
    program = unittest.main(exit=False)
    if program.result.skipped and not program.result.testsRun:
        sys.exit(77)
    sys.exit(not program.result.wasSuccessful())
