"""Compare RDF graphs and result sets using Raptor's N-Triples serializer."""

from collections import Counter, defaultdict
from ctypes import c_float
import json
from math import inf
from pathlib import Path
import re
from tempfile import TemporaryDirectory
import xml.etree.ElementTree as ET

from ..test_types import Namespaces
from ..utils import find_tool, run_command


RDF_FORMATS = {".ttl", ".rdf", ".n3", ".nt"}
XSD = "http://www.w3.org/2001/XMLSchema#"
XSD_STRING = XSD + "string"

_SRX = "{http://www.w3.org/2005/sparql-results#}"

# The smallest and largest values of each integer datatype
_INTEGERS = {
    XSD + "integer": (-inf, inf),
    XSD + "nonNegativeInteger": (0, inf),
    XSD + "positiveInteger": (1, inf),
    XSD + "nonPositiveInteger": (-inf, 0),
    XSD + "negativeInteger": (-inf, -1),
}
for _name, _bits in (("long", 64), ("int", 32), ("short", 16), ("byte", 8)):
    _INTEGERS[XSD + _name] = (-2 ** (_bits - 1), 2 ** (_bits - 1) - 1)
    _INTEGERS[XSD + "unsigned" + _name.capitalize()] = (0, 2 ** _bits - 1)
_DECIMAL = r"[+-]?(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+)"


def numeric_form(text, datatype):
    """Give numbers of one datatype with equal values the same text.

    Other literals, including ill-typed ones, keep their lexical form. That of
    a number is always valid, so it cannot be the same as an ill-typed one.
    """
    if datatype in _INTEGERS and re.fullmatch(r"[+-]?[0-9]+", text) or (
        datatype == XSD + "decimal" and re.fullmatch(_DECIMAL, text)
    ):
        whole, _, fraction = text.lstrip("+-").partition(".")
        whole, fraction = whole.lstrip("0") or "0", fraction.rstrip("0")
        number = f"{whole}.{fraction}" if fraction else whole
        if text[0] == "-" and number != "0":
            number = "-" + number
        if datatype in _INTEGERS:
            # Python limits the digits of int(), and these show enough of the value
            smallest, largest = _INTEGERS[datatype]
            if not smallest <= int(number[:30]) <= largest:
                return text
        return number
    if datatype in (XSD + "float", XSD + "double") and re.fullmatch(
        _DECIMAL + r"(?:[Ee][+-]?[0-9]+)?|[+-]?INF|NaN", text
    ):
        value = float(text)
        if datatype == XSD + "float":
            value = c_float(value).value
        return repr(value).replace("inf", "INF").replace("nan", "NaN")
    return text


def literal(text, datatype=None, language=None):
    """Write a literal like N-Triples. A plain literal is an xsd:string."""
    if language:
        return f'"{text}"@{language.lower()}'
    if datatype in (None, "", XSD_STRING):
        return f'"{text}"'
    return f'"{numeric_form(text, datatype)}"^^<{datatype}>'


def boolean(text):
    """Read the lexical form of an xsd:boolean."""
    value = {"true": True, "1": True, "false": False, "0": False}.get(text.strip())
    if value is None:
        raise ValueError(f"Invalid boolean result: {text.strip()!r}")
    return value


def _parse_xml(content):
    try:
        return ET.fromstring(content)
    except ET.ParseError as exc:
        raise ValueError(f"Invalid SPARQL results XML: {exc}") from exc


def triples(content, source=None):
    """Parse RDF with the same base URI as the original document."""
    suffix = source.suffix if source else ".ttl"
    # Raptor cannot parse an empty file. That is a graph, except in RDF/XML.
    if not content.strip() and suffix != ".rdf":
        return []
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
    # Each triple has its RDF term as the key, so that two terms with the same
    # numeric value stay two triples.
    graph = {}
    for line in output.splitlines():
        subject, predicate, obj = line.removesuffix(" .").split(None, 2)
        value = obj
        if obj.startswith('"'):
            text, _, suffix = obj[1:].rpartition('"')
            if suffix.startswith("@"):
                obj = value = literal(text, language=suffix[1:])
            elif suffix == f"^^<{XSD_STRING}>":
                obj = value = literal(text)
            else:
                value = literal(text, suffix[3:-1])
        graph[subject, predicate, obj] = subject, predicate, value
    return list(graph.values())


def equivalent(actual, expected, lax=False, ordered=False):
    """Compare multisets of tuples up to a single bijection of blank nodes.

    With lax, which is mf:LaxCardinality, an expected tuple can be there fewer
    times, but at least once. With ordered, the tuples must also be in the
    order of the expected ones, some of which lax lets be absent.
    """
    def same(some, others):
        counts, limits = Counter(some), Counter(others)
        if lax:
            if counts.keys() != limits.keys() or any(
                count > limits[row] for row, count in counts.items()
            ):
                return False
        elif counts != limits:
            return False
        # Searching an iterator continues after the last row that it found
        rest = iter(others)
        return not ordered or all(row in rest for row in some)

    if same(actual, expected):
        return True

    def blanks(rows):
        return {v for row in rows for v in row if v.startswith("_:")}

    def projected(rows, labels):
        # Collapse unmapped nodes to prune impossible partial bijections.
        return [
            tuple(labels.get(v) if v.startswith("_:") else v for v in row)
            for row in rows
        ]

    def match(mapping, remaining):
        if not same(
            projected(actual, mapping),
            projected(expected, {v: v for v in mapping.values()}),
        ):
            return False
        if not remaining:
            return True
        node = nodes[len(mapping)]
        return any(match({**mapping, node: v}, remaining - {v}) for v in remaining)

    nodes = sorted(blanks(actual))
    targets = blanks(expected)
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
    """Read the result set's single xsd:boolean."""
    root, props = _result_set(content, source)
    values = props[root, "boolean"]
    if len(values) != 1 or props[root, "solution"]:
        raise ValueError("Expected a single rs:boolean result")
    text, _, datatype = values[0].rpartition('"')
    if not text.startswith('"') or datatype != f"^^<{XSD}boolean>":
        raise ValueError("Expected an xsd:boolean literal")
    return boolean(text[1:])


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
                elif "datatype" in value:
                    value["value"] = numeric_form(value["value"], value["datatype"])
        return json.dumps(value, sort_keys=True)

    rows = [
        tuple(v for key in sorted(row) for v in (json.dumps(key), term(row[key])))
        for row in data["results"]["bindings"]
    ]
    return set(data["head"]["vars"]), rows, data["results"].get("ordered", False)


def xml_boolean(content):
    """Require a SPARQL XML result with a single boolean."""
    root = _parse_xml(content)
    elements = root.findall(_SRX + "boolean")
    if (
        root.tag != _SRX + "sparql"
        or len(elements) != 1
        or len(elements[0])
        or root.find(_SRX + "results") is not None
    ):
        raise ValueError("Expected a single SPARQL XML boolean result")
    return boolean(elements[0].text or "")


def xml_rows(content):
    """Read SPARQL XML bindings. An <unbound/> is the same as no binding."""
    root = _parse_xml(content)

    def children(element, *names):
        if names and (element.text or "").strip():
            raise ValueError(f"Unexpected text in {element.tag} in SPARQL XML results")
        for child in element:
            if child.tag not in [_SRX + name for name in names]:
                raise ValueError(
                    f"Unexpected {child.tag} in {element.tag} in SPARQL XML results"
                )
            if (child.tail or "").strip():
                raise ValueError(
                    f"Unexpected text in {element.tag} in SPARQL XML results"
                )
        return element

    if (
        root.tag != _SRX + "sparql"
        or len(root.findall(_SRX + "head")) != 1
        or len(root.findall(_SRX + "results")) != 1
        or root.find(_SRX + "boolean") is not None
    ):
        raise ValueError("Expected a SPARQL XML bindings result")

    def term(element):
        kind, text = children(element).tag, element.text or ""
        if kind == _SRX + "uri":
            return f"<{text.strip()}>"
        if kind == _SRX + "bnode":
            return f"_:{text.strip()}"
        if kind == _SRX + "literal":
            language = element.get("{http://www.w3.org/XML/1998/namespace}lang")
            return literal(text, element.get("datatype"), language)
        raise ValueError(f"Unknown term in SPARQL XML results: {kind}")

    rows = []
    for result in children(root.find(_SRX + "results"), "result"):
        bindings = []
        for binding in children(result, "binding"):
            value, = children(binding, "uri", "bnode", "literal", "unbound")
            if children(value).tag != _SRX + "unbound":
                bindings.append((binding.get("name"), term(value)))
        rows.append(tuple(v for pair in sorted(bindings) for v in pair))
    variables = {v.get("name") for v in root.iterfind(f"{_SRX}head/{_SRX}variable")}
    # The comparison has always treated the solutions of SRX as unordered
    return variables, rows, False


def same_bindings(actual, expected, lax=False):
    actual_vars, actual_rows, _ = actual
    expected_vars, expected_rows, ordered = expected
    if actual_vars != expected_vars:
        return False
    return equivalent(actual_rows, expected_rows, lax, ordered)
