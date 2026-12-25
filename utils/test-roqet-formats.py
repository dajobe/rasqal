#!/usr/bin/env python3
"""Check the result formats that roqet -r accepts.

usage: test-roqet-formats.py ROQET
"""

import html
import json
import subprocess
import sys


BINDINGS = 'SELECT ?x { VALUES ?x { "value" } }'
BOOLEAN = "ASK {}"
GRAPH = 'CONSTRUCT { <urn:s> <urn:p> "value" } WHERE {}'


def run(roqet, *args):
    return subprocess.run([roqet, "-q", *args], capture_output=True,
                          text=True, timeout=15)


def listed_formats(roqet):
    """Get the names under the -r option of the help message."""
    names = {"bindings": [], "graph": []}
    current = None
    for line in run(roqet, "-h").stdout.splitlines():
        if "For variable bindings" in line:
            current = names["bindings"]
        elif "For RDF graph results" in line:
            current = names["graph"]
        elif current is not None:
            if not line.startswith("      "):
                current = None
            else:
                current.append(line.split()[0])
    return names


def main(roqet):
    failures = 0

    def check(description, result, passed):
        nonlocal failures
        if not passed:
            failures += 1
            print("FAIL: {} (exit {})\nstdout: {!r}\nstderr: {}".format(
                description, result.returncode, result.stdout, result.stderr),
                file=sys.stderr)

    names = listed_formats(roqet)
    # The graph formats depend on how Raptor was built
    if not {"simple", "json", "html", "table"} <= set(names["bindings"]):
        print("FAIL: unexpected formats in help: {}".format(names),
              file=sys.stderr)
        failures += 1

    for name in names["bindings"]:
        result = run(roqet, "-r", name, "-e", BINDINGS)
        check("bindings as " + name, result,
              result.returncode == 0 and "value" in result.stdout)

    for name in names["graph"]:
        result = run(roqet, "-r", name, "-e", GRAPH)
        # RSS and Atom are accepted but then need a channel in the graph
        check("graph as " + name, result,
              "invalid" not in result.stderr and
              (result.returncode == 0 or "No RSS channel" in result.stderr))

    result = run(roqet, "-r", "json", "-e", BINDINGS)
    check("JSON bindings", result, result.returncode == 0 and
          json.loads(result.stdout)["results"]["bindings"][0]["x"]["value"]
          == "value")

    result = run(roqet, "-r", "json", "-e", BOOLEAN)
    check("JSON boolean", result, result.returncode == 0 and
          json.loads(result.stdout)["boolean"] is True)

    for uri, is_link in (("http://example.org/?a=1&b=2", True),
                         ("HTTPS://example.org/", True),
                         ("mailto:user@example.org", True),
                         ("javascript:alert(1)", False),
                         ("JavaScript:alert(1)", False),
                         ("data:text/html,x", False),
                         ("urn:x", False)):
        result = run(roqet, "-r", "html", "-e",
                     "SELECT ?x { VALUES ?x { <" + uri + "> } }")
        text = html.escape(uri)
        cell = '<a href="{0}">{0}</a>'.format(text) if is_link else text
        check("HTML for <" + uri + ">", result, result.returncode == 0 and
              '<span class="uri">' + cell + "</span>" in result.stdout)

    result = run(roqet, "-r", "ntriples", "-e", GRAPH)
    if "ntriples" in names["graph"]:
        check("N-Triples graph", result, result.returncode == 0 and
              result.stdout == '<urn:s> <urn:p> "value" .\n')
    else:
        check("N-Triples without a serializer", result,
              result.returncode != 0 and
              "invalid output result format" in result.stderr)

    result = run(roqet, "-r", "no-such-format", "-e", BINDINGS)
    check("unknown format", result, result.returncode != 0 and
          "invalid output result format" in result.stderr)

    # A graph format does not suit variable bindings
    result = run(roqet, "-r", "ntriples", "-e", BINDINGS)
    check("bindings as N-Triples", result, result.returncode != 0)

    if not failures:
        print("PASS: roqet result formats")
    return failures != 0


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    sys.exit(main(sys.argv[1]))
