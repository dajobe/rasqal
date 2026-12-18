"""Compare RDF graphs and result sets using Raptor's N-Triples serializer."""

from collections import Counter, defaultdict
import json
from pathlib import Path
from tempfile import TemporaryDirectory

from ..test_types import Namespaces
from ..utils import find_tool, run_command


RDF_FORMATS = {".ttl", ".rdf", ".n3", ".nt"}
XSD_STRING = "http://www.w3.org/2001/XMLSchema#string"


def triples(content, source=None):
    """Parse RDF with the same base URI as the original document."""
    if not content.strip():
        return []
    suffix = source.suffix if source else ".ttl"
    base = source.resolve().as_uri() if source else "file:///result.ttl"
    with TemporaryDirectory() as directory:
        path = Path(directory) / ("result" + suffix)
        path.write_text(content, encoding="utf-8")
        status, output, error = run_command(
            [find_tool("to-ntriples") or "to-ntriples", str(path), base]
        )
    if status:
        raise ValueError(f"Cannot parse RDF result: {error}")
    # Raptor escapes newlines in literals. Only the object can contain spaces.
    graph = {}
    for line in output.splitlines():
        subject, predicate, obj = line.removesuffix(" .").split(None, 2)
        if obj.startswith('"'):
            literal, _, suffix = obj.rpartition('"')
            if suffix.startswith("@"):
                obj = literal + '"' + suffix.lower()
            elif suffix == f"^^<{XSD_STRING}>":
                obj = literal + '"'
        graph[subject, predicate, obj] = None
    return list(graph)


def equivalent(actual, expected):
    """Compare multisets of tuples up to a single bijection of blank nodes."""
    left, right = Counter(actual), Counter(expected)
    if left == right:
        return True

    def blanks(rows):
        return {v for row in rows for v in row if v.startswith("_:")}

    def projected(rows, labels):
        # Collapse unmapped nodes to prune impossible partial bijections.
        result = Counter()
        for row, count in rows.items():
            key = tuple(labels.get(v) if v.startswith("_:") else v for v in row)
            result[key] += count
        return result

    def match(mapping, remaining):
        if projected(left, mapping) != projected(right, {v: v for v in mapping.values()}):
            return False
        if not remaining:
            return True
        node = nodes[len(mapping)]
        return any(match({**mapping, node: v}, remaining - {v}) for v in remaining)

    nodes = sorted(blanks(left))
    targets = blanks(right)
    return len(nodes) == len(targets) and match({}, targets)


def _result_set(content, source):
    """Collect DAWG result-set properties and identify the single root."""
    props = defaultdict(list)
    roots = []
    for subject, predicate, obj in triples(content, source):
        if predicate == f"<{Namespaces.RDF}type>" and obj == f"<{Namespaces.RS}ResultSet>":
            roots.append(subject)
        if predicate.startswith(f"<{Namespaces.RS}"):
            props[subject, predicate[len(Namespaces.RS) + 1:-1]].append(obj)
    root, = roots
    return root, props


def rdf_boolean(content, source):
    """Read the lexical form of the result set's single xsd:boolean."""
    root, props = _result_set(content, source)
    values = props[root, "boolean"]
    if len(values) != 1 or props[root, "solution"]:
        raise ValueError("Expected a single rs:boolean result")
    literal, _, datatype = values[0].rpartition('"')
    boolean_type = "^^<http://www.w3.org/2001/XMLSchema#boolean>"
    if not literal.startswith('"') or datatype != boolean_type:
        raise ValueError("Expected an xsd:boolean literal")
    return literal[1:]


def rdf_rows(content, source=None):
    """Read DAWG result-set RDF, retaining empty solutions and duplicate rows."""
    root, props = _result_set(content, source)
    if props[root, "boolean"]:
        raise ValueError("Expected RDF bindings, found a Boolean result")
    solutions = props[root, "solution"]
    indexed = any(props[s, "index"] for s in solutions)
    if indexed:
        # roqet emits solutions in order, but omits rs:index on output.
        def index(s):
            value, = props[s, "index"]
            return int(value.split('"')[1])

        solutions.sort(key=index)

    rows = []
    for solution in solutions:
        bindings = []
        for binding in props[solution, "binding"]:
            variable, = props[binding, "variable"]
            value, = props[binding, "value"]
            bindings.append((variable, value))
        rows.append(tuple(v for pair in sorted(bindings) for v in pair))
    return set(props[root, "resultVariable"]), rows, indexed


def json_boolean(content):
    """Require a JSON Boolean, including when the value is false."""
    data = json.loads(content)
    if (
        not isinstance(data, dict)
        or not isinstance(data.get("boolean"), bool)
        or "results" in data
    ):
        raise ValueError("Expected a JSON boolean result")
    return data["boolean"]


def json_rows(content):
    """Keep JSON term metadata while allowing consistent blank node renaming."""
    data = json.loads(content)

    if "boolean" in data or not isinstance(data["results"]["bindings"], list):
        raise ValueError("Expected JSON result bindings")

    def term(value):
        if isinstance(value, dict):
            if value.get("type") == "bnode":
                return "_:" + value["value"]
            if value.get("type") == "literal":
                if "xml:lang" in value:
                    value["xml:lang"] = value["xml:lang"].lower()
                elif value.get("datatype") == XSD_STRING:
                    del value["datatype"]
        return json.dumps(value, sort_keys=True)

    rows = [
        tuple(v for key in sorted(row) for v in (json.dumps(key), term(row[key])))
        for row in data["results"]["bindings"]
    ]
    return set(data["head"]["vars"]), rows, data["results"].get("ordered", False)


def same_bindings(actual, expected):
    actual_vars, actual_rows, _ = actual
    expected_vars, expected_rows, ordered = expected
    if actual_vars != expected_vars:
        return False
    if ordered:
        actual_rows = [(str(i), *row) for i, row in enumerate(actual_rows)]
        expected_rows = [(str(i), *row) for i, row in enumerate(expected_rows)]
    return equivalent(actual_rows, expected_rows)
