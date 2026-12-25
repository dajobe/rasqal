"""Test SERVICE ?var against loopback endpoints that count requests."""

import os
import socket
import subprocess
import sys
import tempfile
from http.server import BaseHTTPRequestHandler, HTTPServer
from threading import Thread


RESULTS_TEMPLATE = """<sparql xmlns="http://www.w3.org/2005/sparql-results#">
  <head>{}</head>
  <results>{}</results>
</sparql>
"""


def results(names, *rows):
    """Format rows of URIs as SPARQL XML results"""
    head = "".join('<variable name="{}"/>'.format(name) for name in names)
    body = "".join(
        "<result>" + "".join(
            '<binding name="{}"><uri>{}</uri></binding>'.format(name, uri)
            for name, uri in row.items()) + "</result>"
        for row in rows)
    return RESULTS_TEMPLATE.format(head, body).encode("utf-8")


RESPONSES = {
    "/a": results(["o"], {"o": "urn:a1"}, {"o": "urn:a2"}),
    # The endpoints declare different columns, one not in the pattern
    "/b": results(["extra", "o"], {"extra": "urn:x", "o": "urn:b1"}),
    "/none": results(["o"]),
    # Each of these gives the next endpoint in ?e, ?e2 or ?e3
    "/first": results(["e"], {"e": "@BASE@/next2"}),
    "/next2": results(["e2"], {"e2": "@BASE@/next3"}),
    "/next3": results(["e3"], {"e3": "@BASE@/b"}),
    "/malformed": results(["o"], {"o": "urn:m1"})[:-30],
}


class ServiceHandler(BaseHTTPRequestHandler):
    def do_GET(self):
        path = self.path.split("?")[0]
        self.server.requests.append(path)
        body = RESPONSES[path].replace(
            b"@BASE@", "http://127.0.0.1:{}".format(
                self.server.server_port).encode("ascii"))
        self.send_response(200)
        self.send_header("Content-Type", "application/sparql-results+xml")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, *args):
        pass


def get_closed_port():
    """Get a port that refuses connections, since its listener has gone"""
    with socket.socket() as listener:
        listener.bind(("127.0.0.1", 0))
        return listener.getsockname()[1]


class Checker:
    def __init__(self, roqet, server):
        self.roqet = roqet
        self.server = server
        self.base = "http://127.0.0.1:{}".format(server.server_port)
        self.refused_base = "http://127.0.0.1:{}".format(get_closed_port())
        self.failures = 0

    def expand(self, text):
        """Replace {a} with the URI of endpoint /a, and so on"""
        for path in list(RESPONSES) + ["/refused"]:
            base = self.base
            if path == "/refused":
                base = self.refused_base
            text = text.replace("{" + path[1:] + "}",
                                "<" + base + path + ">")
        return text

    def check(self, description, query, rows=None, *, requests=(),
              errors=(), no_net=False, data=None, graph=None,
              warnings=None):
        """Run a query and check its rows, or its errors if rows is None

        requests lists every request expected in order, by endpoint path.
        roqet exits non-zero for a logged error even if SILENT handles it,
        so the status is only checked when no error is expected.  Warnings
        are off unless warnings gives the expected number of warnings for
        an endpoint that is not bound.
        """
        level = "0" if warnings is None else "10"
        command = [self.roqet, "-q", "-W", level, "-r", "tsv"]
        if no_net:
            command.extend(["-f", "noNet=1"])
        if data:
            command.extend(["-D", data])
        if graph:
            command.extend(["-G", graph])
        command.extend(["-e", self.expand(query)])

        self.server.requests = []
        result = subprocess.run(
            command,
            env=dict(os.environ, NO_PROXY="127.0.0.1", no_proxy="127.0.0.1"),
            capture_output=True, text=True, timeout=15,
        )
        seen = self.server.requests

        problems = []
        if seen != list(requests):
            problems.append("requests were {}, expected {}".format(
                seen, list(requests)))
        for error in errors:
            if self.expand(error) not in result.stderr:
                problems.append("missing error {!r}".format(error))
        if rows is None:
            if result.returncode == 0:
                problems.append("query did not fail")
        else:
            lines = sorted(result.stdout.splitlines()[1:])
            expected = sorted(self.expand("\t".join(row)) for row in rows)
            if lines != expected:
                problems.append("rows were {}, expected {}".format(
                    lines, expected))
            if "Query execution failed" in result.stderr:
                problems.append("query failed")
            if not errors and warnings is None and result.returncode:
                problems.append("exit status {}".format(result.returncode))

        if warnings is not None:
            count = result.stderr.count(
                "SERVICE SILENT endpoint variable ?e is not bound")
            if count != warnings:
                problems.append("{} warnings, expected {}".format(
                    count, warnings))

        if not problems:
            print("PASS: {} (requests: {})".format(
                description, " ".join(seen) if seen else "none"))
            return

        self.failures += 1
        print("FAIL: {}\n  {}\nstderr: {}".format(
            description, "\n  ".join(problems), result.stderr),
            file=sys.stderr)


def run_checks(checker, data):
    check = checker.check
    pattern = "{ <urn:s> <urn:p> ?o }"
    a_rows = [("{a}", "<urn:a1>"), ("{a}", "<urn:a2>")]
    b_rows = [("{b}", "<urn:b1>")]

    # Endpoint bound by the rest of the group
    check("VALUES with one endpoint",
          "SELECT ?e ?o { VALUES ?e { {a} } SERVICE ?e " + pattern + " }",
          a_rows, requests=["/a"])
    check("VALUES with two endpoints",
          "SELECT ?e ?o { VALUES ?e { {a} {b} } SERVICE ?e " + pattern + " }",
          a_rows + b_rows, requests=["/a", "/b"])
    check("repeated bindings make one request each",
          "SELECT ?n ?e ?o { VALUES (?n ?e) "
          "{ (1 {a}) (2 {b}) (3 {a}) (4 {b}) } SERVICE ?e " + pattern + " }",
          [(n,) + row for n, rows in
           (("1", a_rows), ("2", b_rows), ("3", a_rows), ("4", b_rows))
           for row in rows],
          requests=["/a", "/b"])
    check("BIND endpoint",
          "SELECT ?e ?o { BIND({b} AS ?e) SERVICE ?e " + pattern + " }",
          b_rows, requests=["/b"])
    check("endpoints bound by a triple pattern",
          "SELECT ?e ?o { ?s <urn:endpoint> ?e SERVICE ?e " + pattern + " }",
          a_rows + a_rows + b_rows, requests=["/a", "/b"], data=data)
    check("VALUES after SERVICE",
          "SELECT ?e ?o { SERVICE ?e " + pattern + " VALUES ?n { 1 } "
          "VALUES ?e { {a} {b} } }",
          a_rows + b_rows, requests=["/a", "/b"])
    check("results join with the solution",
          "SELECT ?e ?o { VALUES (?e ?o) { ({a} <urn:a2>) ({b} <urn:a2>) } "
          "SERVICE ?e " + pattern + " }",
          a_rows[1:], requests=["/a", "/b"])
    check("OPTIONAL SERVICE",
          "SELECT ?e ?o { VALUES ?e { {none} {b} } "
          "OPTIONAL { SERVICE ?e " + pattern + " } }",
          [("{none}", "")] + b_rows, requests=["/none", "/b"])
    check("no solutions to join makes no request",
          "SELECT ?e ?o { VALUES ?e { } SERVICE ?e " + pattern + " }", [])

    # Trailing VALUES
    check("trailing VALUES",
          "SELECT ?e ?o { SERVICE ?e " + pattern + " } "
          "VALUES ?e { {a} {b} }",
          a_rows + b_rows, requests=["/a", "/b"])
    check("trailing VALUES joins the whole pattern",
          "SELECT ?n ?e ?o { VALUES ?n { 1 2 3 } SERVICE ?e " + pattern + " } "
          "VALUES (?e ?n ?o) { ({a} 1 UNDEF) ({b} 2 UNDEF) ({a} 3 <urn:a2>) }",
          [("1",) + row for row in a_rows] + [("2",) + b_rows[0]] +
          [("3",) + a_rows[1]],
          requests=["/a", "/b"])
    check("trailing VALUES and a FILTER over the SERVICE",
          "SELECT ?e ?o { SERVICE ?e " + pattern + " FILTER(?o != <urn:a1>) } "
          "VALUES ?e { {a} {b} }",
          a_rows[1:] + b_rows, requests=["/a", "/b"])
    check("trailing VALUES is not visible in the FILTER",
          "SELECT ?e ?o { SERVICE ?e " + pattern + " FILTER(BOUND(?e)) } "
          "VALUES ?e { {a} }", [], requests=["/a"])
    check("trailing VALUES in a sub-SELECT",
          "SELECT ?n ?o { VALUES ?n { 1 } { SELECT ?o { "
          "SERVICE ?e " + pattern + " } VALUES ?e { {a} {b} } } }",
          [("1", o) for _, o in a_rows + b_rows], requests=["/a", "/b"])
    check("trailing VALUES in a sub-SELECT with a pattern",
          "SELECT ?n ?o { { SELECT ?n ?o { VALUES ?n { 1 2 } "
          "SERVICE ?e " + pattern + " } VALUES (?n ?e) { (2 {b}) } } }",
          [("2", "<urn:b1>")], requests=["/b"])
    check("trailing VALUES is joined after GROUP BY",
          "SELECT (COUNT(?o) AS ?n) { SERVICE ?e " + pattern + " } "
          "GROUP BY ?o VALUES ?e { {a} }",
          errors=["SERVICE endpoint variable ?e is not bound"])

    # SERVICE below other operators
    check("SERVICE in a group with a FILTER",
          "SELECT ?e ?o { VALUES ?e { {a} {b} } "
          "{ SERVICE ?e " + pattern + " FILTER(?o != <urn:a1>) } }",
          a_rows[1:] + b_rows, requests=["/a", "/b"])
    check("SERVICE in a group with a FILTER before VALUES",
          "SELECT ?e ?o { { SERVICE ?e " + pattern + " FILTER(?o != <urn:a1>) }"
          " VALUES ?e { {a} {b} } }",
          a_rows[1:] + b_rows, requests=["/a", "/b"])
    check("OPTIONAL SERVICE in a group with a FILTER",
          "SELECT ?e ?o { VALUES ?e { {a} {none} {b} } "
          "OPTIONAL { { SERVICE ?e " + pattern + " FILTER(?o != <urn:b1>) } } }",
          a_rows + [("{none}", ""), ("{b}", "")],
          requests=["/a", "/none", "/b"])
    check("OPTIONAL SERVICE wrapped in a BIND",
          "SELECT ?e ?x { VALUES ?e { {a} {none} } "
          "OPTIONAL { { SERVICE ?e " + pattern + " BIND(?o AS ?x) } } }",
          a_rows + [("{none}", "")], requests=["/a", "/none"])
    check("SERVICE in a group with a BIND",
          "SELECT ?e ?o ?x { VALUES ?e { {a} {b} } "
          "{ SERVICE ?e " + pattern + " BIND(STR(?o) AS ?x) } }",
          [row + (row[1].replace("<", '"').replace(">", '"'),)
           for row in a_rows + b_rows], requests=["/a", "/b"])
    check("SERVICE in GRAPH with a variable",
          "SELECT ?e ?o { VALUES ?e { {a} {b} } "
          "GRAPH ?g { SERVICE ?e " + pattern + " } }",
          a_rows + b_rows, requests=["/a", "/b"], graph=data)
    check("SERVICE in UNION is not bound from outside",
          "SELECT ?e ?o { VALUES ?e { {a} } "
          "{ SERVICE ?e " + pattern + " } UNION { VALUES ?o { 1 } } }",
          errors=["SERVICE endpoint variable ?e is not bound"])

    # One SERVICE giving the endpoint of another
    next2 = "SERVICE ?e { ?x <urn:next> ?e2 } "
    next3 = "SERVICE ?e2 { ?y <urn:next> ?e3 } "
    last = "SERVICE ?e3 " + pattern
    for description, services in (
            ("in order", next2 + next3 + last),
            ("in reverse order", last + next3 + next2),
            ("in mixed order", next3 + last + next2)):
        check("chained SERVICE " + description,
              "SELECT ?o { VALUES ?e { {next2} } " + services + " }",
              [("<urn:b1>",)], requests=["/next2", "/next3", "/b"])
    for description, partial, count in (
            ("UNDEF", "VALUES ?e2 { UNDEF } ", 1),
            ("partial UNION", "{ VALUES ?e2 { {next3} } } UNION "
             "{ VALUES ?n { 1 } } ", 2)):
        check("constant SERVICE chain with " + description,
              "SELECT ?o { SERVICE {first} { ?s <urn:next> ?e } " +
              partial + next2 + next3 + last + " }",
              [("<urn:b1>",)] * count,
              requests=["/first", "/next2", "/next3", "/b"])
    check("OPTIONAL supplies an endpoint before partial VALUES",
          "SELECT ?o { OPTIONAL { VALUES ?e { {next2} } } "
          "VALUES (?n ?e2) { (1 UNDEF) (2 {next3}) } " +
          next2 + next3 + last + " }",
          [("<urn:b1>",)] * 2, requests=["/next2", "/next3", "/b"])
    check("chained SERVICE with trailing VALUES",
          "SELECT ?o { " + last + next3 + next2 + " } VALUES ?e { {next2} }",
          [("<urn:b1>",)], requests=["/next2", "/next3", "/b"])
    check("chained SERVICE from an EXISTS outer endpoint",
          "SELECT ?e { VALUES ?e { {next2} } FILTER EXISTS { " +
          last + next3 + next2 + " } }",
          [("{next2}",)], requests=["/next2", "/next3", "/b"])
    check("SERVICE patterns that bind each other's endpoints",
          "SELECT ?e2 ?o { VALUES ?e { {next2} } SERVICE ?e2 { ?e ?p ?e3 } "
          "SERVICE ?e { ?x ?q ?e2 } SERVICE ?e3 " + pattern + " }",
          [("{next3}", "<urn:b1>")], requests=["/next2", "/next3", "/b"])

    # A failed request
    check("SILENT with a failing and a working endpoint",
          "SELECT ?e ?o { VALUES ?e { {refused} {a} } "
          "SERVICE SILENT ?e " + pattern + " }",
          [("{refused}", "")] + a_rows, requests=["/a"],
          errors=["Failed to fetch"])
    check("SILENT with a malformed response",
          "SELECT ?e ?o { VALUES ?e { {malformed} {b} } "
          "SERVICE SILENT ?e " + pattern + " }",
          [("{malformed}", "")] + b_rows, requests=["/malformed", "/b"],
          errors=["XML"])
    check("failing endpoint",
          "SELECT ?e ?o { VALUES ?e { {a} {refused} } "
          "SERVICE ?e " + pattern + " }",
          requests=["/a"], errors=["SERVICE ?e failed for endpoint {refused}"])

    # A binding that cannot be an endpoint
    check("non-IRI binding",
          "SELECT ?e ?o { VALUES ?e { 'text' } SERVICE ?e " + pattern + " }",
          errors=["variable ?e is bound to 'text' which is not an IRI"])
    check("SILENT non-IRI binding",
          "SELECT ?e ?o { VALUES ?e { 'text' {b} } "
          "SERVICE SILENT ?e " + pattern + " }",
          [('"text"', "")] + b_rows, requests=["/b"])
    check("unbound variable",
          "SELECT ?e ?o { SERVICE ?e " + pattern + " }",
          errors=["SERVICE endpoint variable ?e is not bound"])
    check("SILENT unbound variable",
          "SELECT ?n ?o { VALUES (?n ?e) { (1 UNDEF) (2 {b}) } "
          "SERVICE SILENT ?e " + pattern + " }",
          [("1", ""), ("2", "<urn:b1>")], requests=["/b"], warnings=1)
    check("SILENT unbound variable warns once for all solutions",
          "SELECT ?n ?o { VALUES (?n ?e) { (1 UNDEF) (2 UNDEF) (3 {b}) "
          "(4 UNDEF) } SERVICE SILENT ?e " + pattern + " }",
          [("1", ""), ("2", ""), ("3", "<urn:b1>"), ("4", "")],
          requests=["/b"], warnings=1)
    check("SILENT unbound variable warns once in EXISTS",
          "SELECT ?n { VALUES ?n { 1 2 3 } "
          "FILTER EXISTS { SERVICE SILENT ?e " + pattern + " } }",
          [("1",), ("2",), ("3",)], warnings=1)
    check("SILENT unbound variable warns for each SERVICE",
          "SELECT ?o { { SERVICE SILENT ?e " + pattern + " } UNION "
          "{ SERVICE SILENT ?e " + pattern + " } }",
          [("",), ("",)], warnings=2)
    check("SILENT with only bound endpoints does not warn",
          "SELECT ?e ?o { VALUES ?e { {b} } "
          "SERVICE SILENT ?e " + pattern + " }",
          b_rows, requests=["/b"], warnings=0)

    # Correlated with the solution outside an EXISTS
    check("SERVICE in EXISTS",
          "SELECT ?e { VALUES ?e { {none} {a} } "
          "FILTER EXISTS { SERVICE ?e " + pattern + " } }",
          [("{a}",)], requests=["/none", "/a"])
    check("SERVICE and VALUES in EXISTS",
          "SELECT ?n { VALUES ?n { 1 2 } "
          "FILTER EXISTS { VALUES ?e { {none} {a} } "
          "SERVICE ?e " + pattern + " } }",
          [("1",), ("2",)], requests=["/none", "/a", "/none", "/a"])

    check("EXISTS outer endpoint is used before an inner one",
          "SELECT ?e { VALUES ?e { {a} } FILTER EXISTS { "
          "VALUES ?e { {refused} {b} {a} } SERVICE ?e " + pattern + " } }",
          [("{a}",)], requests=["/a"])
    check("EXISTS outer endpoint without an equal inner one",
          "SELECT ?e { VALUES ?e { {a} } FILTER EXISTS { "
          "VALUES ?e { {refused} {b} } SERVICE ?e " + pattern + " } }",
          [], requests=["/a"])

    # Network access
    check("noNet",
          "SELECT ?e ?o { VALUES ?e { {a} {b} } SERVICE ?e " + pattern + " }",
          no_net=True, errors=["Network access denied for SERVICE",
                               "SERVICE ?e failed for endpoint {a}"])
    check("noNet with an outer endpoint in EXISTS",
          "SELECT ?e { VALUES ?e { {a} } FILTER EXISTS { "
          "VALUES ?e { {b} {a} } SERVICE ?e " + pattern + " } }",
          no_net=True, errors=["SERVICE ?e failed for endpoint {a}"])
    check("SILENT noNet",
          "SELECT ?e ?o { VALUES ?e { {a} {b} } "
          "SERVICE SILENT ?e " + pattern + " }",
          [("{a}", ""), ("{b}", "")], no_net=True)


def main(roqet):
    with HTTPServer(("127.0.0.1", 0), ServiceHandler) as server:
        server.requests = []
        worker = Thread(target=server.serve_forever, daemon=True)
        worker.start()
        try:
            checker = Checker(roqet, server)
            with tempfile.TemporaryDirectory() as directory:
                data = os.path.join(directory, "endpoints.nt")
                with open(data, "w", encoding="utf-8") as stream:
                    stream.write(checker.expand(
                        "<urn:x1> <urn:endpoint> {a} .\n"
                        "<urn:x2> <urn:endpoint> {b} .\n"
                        "<urn:x3> <urn:endpoint> {a} .\n"))
                run_checks(checker, data)
            return 1 if checker.failures else 0
        finally:
            server.shutdown()
            worker.join()


if __name__ == "__main__":
    sys.exit(main(sys.argv[1]))
