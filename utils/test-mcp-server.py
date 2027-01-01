#!/usr/bin/env python3
"""
MCP Server Smoke Tests

A simple test suite to verify the Rasqal MCP server is working correctly.

This is a basic smoke test, to verify that the server responds with
valid JSON for each tool, both to clients that send initialize and to
those that send the protocol version in _meta of each request.

In particular it will only work in the source tree since it hardcodes
paths to test data files and binaries.

Usage: test-mcp-server.py [SERVER [SCHEMA-DIR]]

With SCHEMA-DIR this also checks messages against the published JSON
Schemas, which needs the Python jsonschema module.  SCHEMA-DIR is the
schema/ directory of
https://github.com/modelcontextprotocol/modelcontextprotocol
which has a REVISION/schema.json file for each protocol revision.

"""

import json
import os
import subprocess
import sys
import tempfile
import time
from typing import Dict, Any, List, Optional, Union

# The revision that has the protocol version in _meta
MODERN_VERSION = "2026-07-28"

# The newest revision that uses initialize
LEGACY_VERSION = "2025-11-25"

# The other revisions that use initialize
OLDER_VERSIONS = ("2025-06-18", "2024-11-05")

META_VERSION = "io.modelcontextprotocol/protocolVersion"
META_CAPABILITIES = "io.modelcontextprotocol/clientCapabilities"
META_SERVER_INFO = "io.modelcontextprotocol/serverInfo"

ANIMALS = {"uri": "../data/animals.nt", "format": "ntriples", "type": "background"}


class SchemaChecker:
    """Check messages against the published JSON Schemas"""

    RESULTS = {
        "initialize": "InitializeResult",
        "ping": "EmptyResult",
        "server/discover": "DiscoverResult",
        "tools/list": "ListToolsResult",
        "tools/call": "CallToolResult",
    }
    REQUESTS = {
        "server/discover": "DiscoverRequest",
        "tools/list": "ListToolsRequest",
        "tools/call": "CallToolRequest",
    }

    def __init__(self, schema_dir: str):
        import jsonschema

        self.jsonschema = jsonschema
        self.schema_dir = schema_dir
        self.schemas = {}
        self.count = 0

    def check(self, version: str, names: List[str], message: Any):
        """Check a message against the first of names that is defined"""
        if version not in self.schemas:
            path = os.path.join(self.schema_dir, version, "schema.json")
            with open(path, encoding="utf-8") as f:
                self.schemas[version] = json.load(f)
        schema = self.schemas[version]

        key = "$defs" if "$defs" in schema else "definitions"
        name = next(name for name in names if name in schema[key])
        schema = dict(schema, **{"$ref": f"#/{key}/{name}"})
        validator = self.jsonschema.validators.validator_for(schema)
        validator(schema).validate(message)
        self.count += 1

    def check_reply(self, version: str, request: Any, reply: Dict[str, Any]):
        """Check a reply and, if it is not an error, the request"""
        if "error" in reply:
            names = ["JSONRPCErrorResponse", "JSONRPCError"]
            if reply["error"].get("code") == -32022:
                names.insert(0, "UnsupportedProtocolVersionError")
            # 2024-11-05 and 2025-06-18 have no way to reply without an id
            self.check(
                version if "id" in reply else MODERN_VERSION, names, reply
            )
            return

        method = request["method"]
        self.check(version, [self.RESULTS[method]], reply["result"])
        self.check(
            version, ["JSONRPCResultResponse", "JSONRPCResponse"], reply
        )
        if version == MODERN_VERSION:
            self.check(version, [self.REQUESTS[method]], request)

        if method == "tools/list":
            for tool in reply["result"]["tools"]:
                self.jsonschema.Draft202012Validator.check_schema(
                    tool["inputSchema"]
                )


class MCPServerTester:
    def __init__(
        self,
        server_path: str = "./rasqal-mcp-server",
        checker: Optional[SchemaChecker] = None,
    ):
        self.server_path = server_path
        self.server_process = None
        self.checker = checker
        # Revision of the requests; add_meta() is used if it is MODERN_VERSION
        self.version = LEGACY_VERSION

    def start_server(self) -> bool:
        """Start the MCP server process"""
        try:
            print(f"  Starting server: {self.server_path}")
            self.server_process = subprocess.Popen(
                [self.server_path],
                stdin=subprocess.PIPE,
                stdout=subprocess.PIPE,
                # Not a pipe, which would fill up as nothing reads it
                stderr=subprocess.DEVNULL,
                text=True,
                bufsize=0,  # Unbuffered
            )

            # Wait for server to start
            time.sleep(0.2)

            # Check if process is still running
            if self.server_process.poll() is not None:
                print("  ❌ Server process exited unexpectedly")
                return False

            print("  ✅ Server started successfully")

            print("  ✅ Server initialized successfully")
            return True
        except Exception as e:
            print(f"Failed to start server: {e}")
            return False

    def stop_server(self):
        """Stop the MCP server process"""
        if self.server_process:
            self.server_process.terminate()
            try:
                self.server_process.wait(timeout=3.0)
            except subprocess.TimeoutExpired:
                print("  ⚠️  Server didn't terminate gracefully, killing...")
                self.server_process.kill()
                self.server_process.wait()

    def send_request(
        self, request: Union[Dict[str, Any], str], timeout: float = 5.0
    ) -> Optional[Dict[str, Any]]:
        """Send a JSON-RPC request to the server and return the response

        A string is sent as it is, to test requests that are not valid.
        """
        if not self.server_process:
            return None

        if isinstance(request, dict) and self.version == MODERN_VERSION:
            request = self.add_meta(request)

        try:
            import select
            import signal

            def timeout_handler(signum, frame):
                raise TimeoutError("Timeout in send_request")

            # Set up timeout for the entire operation
            signal.signal(signal.SIGALRM, timeout_handler)
            signal.alarm(int(timeout) + 1)  # Add 1 second buffer

            try:
                # Send request
                if isinstance(request, str):
                    request_str = request + "\n"
                else:
                    request_str = json.dumps(request) + "\n"
                self.server_process.stdin.write(request_str)
                self.server_process.stdin.flush()

                # Check if stdout has data available
                ready, _, _ = select.select(
                    [self.server_process.stdout], [], [], timeout
                )
                if not ready:
                    print(f"  ⏰ Timeout waiting for response after {timeout}s")
                    return None

                response = self.server_process.stdout.readline()
                if response:
                    try:
                        reply = json.loads(response)
                        if isinstance(request, dict) and not self.same_id(
                            request.get("id"), reply.get("id")
                        ):
                            print(
                                f"  ❌ Response id {reply.get('id')!r} is not"
                                f" the request id {request.get('id')!r}"
                            )
                            return None
                        if not self.check_reply(request, reply):
                            return None
                        return reply
                    except json.JSONDecodeError as e:
                        print(f"  ❌ Invalid JSON response: {e}")
                        print(f"  Raw response: {response[:100]}...")
                        return None
                return None
            finally:
                signal.alarm(0)  # Cancel timeout

        except TimeoutError:
            print(f"  ⏰ Operation timed out after {timeout}s")
            return None
        except Exception as e:
            print(f"Error sending request: {e}")
            return None

    @staticmethod
    def add_meta(request: Dict[str, Any]) -> Dict[str, Any]:
        """Add _meta to a request that has none"""
        params = request.get("params", {})
        if "_meta" in params:
            return request
        meta = {META_VERSION: MODERN_VERSION, META_CAPABILITIES: {}}
        return dict(request, params=dict(params, _meta=meta))

    def check_reply(self, request: Any, reply: Dict[str, Any]) -> bool:
        """Check what every reply must have"""
        if ("result" in reply) == ("error" in reply):
            print(f"  ❌ Reply must have one of result and error: {reply}")
            return False

        version = self.version
        if "result" in reply:
            result = reply["result"]
            method = request["method"]
            if method == "initialize":
                version = result["protocolVersion"]

            if version == MODERN_VERSION:
                members = {"resultType", "_meta"}
                if method in ("tools/list", "server/discover"):
                    members |= {"ttlMs", "cacheScope"}
                missing = members - set(result)
                if missing:
                    print(f"  ❌ {method} result has no {sorted(missing)}")
                    return False
                if result["resultType"] != "complete" or not result["_meta"].get(
                    META_SERVER_INFO, {}
                ).get("name"):
                    print(f"  ❌ Invalid resultType or serverInfo: {result}")
                    return False
            elif "resultType" in result:
                print(f"  ❌ resultType in reply to an older client: {result}")
                return False

        if self.checker:
            try:
                self.checker.check_reply(version, request, reply)
            except self.checker.jsonschema.ValidationError as e:
                print(f"  ❌ Not valid in the {version} schema: {e.message}")
                return False

        return True

    def expect_error(
        self, name: str, request: Any, code: int, response_id: Any
    ) -> Optional[Dict[str, Any]]:
        """Send a request and check that the reply is a protocol error"""
        response = self.send_request(request)
        if not response:
            print(f"  ❌ No valid response for {name}")
            return None
        if response.get("error", {}).get("code") != code or not self.same_id(
            response.get("id"), response_id
        ):
            print(f"  ❌ Expected error {code} for {name}, got {response}")
            return None
        return response["error"]

    @staticmethod
    def same_id(id1: Any, id2: Any) -> bool:
        """Check that ids are equal and of the same type: 1 is not "1" """
        return type(id1) is type(id2) and id1 == id2

    @staticmethod
    def execute_request(request_id: Any, **arguments) -> Dict[str, Any]:
        """Make a request to call the execute_sparql_query tool"""
        return {
            "jsonrpc": "2.0",
            "method": "tools/call",
            "params": {"name": "execute_sparql_query", "arguments": arguments},
            "id": request_id,
        }

    def test_ids(self) -> bool:
        """Test that a response has the same id as the request"""
        print("Testing ids...")

        for request_id in (0, 1, -5, 2**70, "1", "", 'quote" and \\', "caf\u00e9", 1.0):
            request = {"jsonrpc": "2.0", "method": "tools/list", "id": request_id}
            response = self.send_request(request)
            if not response or "result" not in response:
                print(f"  ❌ No valid response for id {request_id!r}")
                return False

        print("  ✅ ids working")
        return True

    def test_errors(self) -> bool:
        """Test the responses to requests that are not valid"""
        print("Testing errors...")

        # Description, request, expected error code, expected id
        tests = [
            ("not JSON", "{oops", -32700, None),
            ("not an object", "[1]", -32600, None),
            ("no method", {"jsonrpc": "2.0", "id": 2}, -32600, 2),
            ("no jsonrpc", '{"method":"tools/list","id":2}', -32600, 2),
            (
                "unknown jsonrpc version",
                {"jsonrpc": "1.0", "method": "tools/list", "id": 2},
                -32600,
                2,
            ),
            (
                "jsonrpc version that is not a string",
                {"jsonrpc": 2.0, "method": "tools/list", "id": 2},
                -32600,
                2,
            ),
            ("null id", '{"jsonrpc":"2.0","method":"ping","id":null}', -32600, None),
            ("array id", '{"jsonrpc":"2.0","method":"ping","id":[1]}', -32600, None),
            (
                "fractional id",
                '{"jsonrpc":"2.0","method":"tools/list","id":1.5}',
                -32600,
                None,
            ),
            (
                "unknown method",
                {"jsonrpc": "2.0", "method": "nope", "id": 3},
                -32601,
                3,
            ),
            (
                # The server never returns a cursor, so none is valid
                "unknown cursor",
                {
                    "jsonrpc": "2.0",
                    "method": "tools/list",
                    "params": {"cursor": "nope"},
                    "id": 4,
                },
                -32602,
                4,
            ),
            (
                "unknown tool",
                {
                    "jsonrpc": "2.0",
                    "method": "tools/call",
                    "params": {"name": "nope", "arguments": {}},
                    "id": 4,
                },
                -32602,
                4,
            ),
            (
                "no tool name",
                {"jsonrpc": "2.0", "method": "tools/call", "params": {}, "id": 5},
                -32602,
                5,
            ),
            (
                "arguments that are not an object",
                {
                    "jsonrpc": "2.0",
                    "method": "tools/call",
                    "params": {"name": "list_formats", "arguments": [1]},
                    "id": "6",
                },
                -32602,
                "6",
            ),
        ]

        for name, request, code, response_id in tests:
            if not self.expect_error(name, request, code, response_id):
                return False

        print(f"  ✅ errors working - {len(tests)} requests")
        return True

    def test_tool_errors(self) -> bool:
        """Test the results of tools that fail"""
        print("Testing tool errors...")

        query = "SELECT * WHERE { ?s ?p ?o }"
        with tempfile.TemporaryDirectory() as directory:

            def data(name: str, content: bytes) -> Dict[str, str]:
                path = os.path.join(directory, name)
                with open(path, "wb") as f:
                    f.write(content)
                return {"uri": path, "type": "background", "format": "ntriples"}

            good = b"<http://example.org/a> <http://example.org/b> 'c' .\n"
            good = good.replace(b"'", b'"')
            bad = data("bad.nt", good + b"<http://example.org/a> broken\n")
            # The error message quotes the first byte of the e-acute
            utf8 = data("utf8.nt", b"<http://example.org/a> \xc3\xa9 .\n")
            many = data("many.nt", b"<http://example.org/a> broken\n" * 50)
            missing = os.path.join(directory, "missing.nt")

            # Description, tool arguments, expected text
            tests = [
                ("no query", {}, "query"),
                ("query that is not a string", {"query": 1}, "query"),
                ("empty query", {"query": ""}, "Query parse error"),
                ("bad query", {"query": "SELECT *\nWHERE {"}, "line 2"),
                (
                    "undeclared prefix",
                    {"query": "SELECT * WHERE { ?s ex:p ?o }"},
                    '"ex:p" was not declared',
                ),
                (
                    "unknown query language",
                    {"query": query, "query_language": "nope"},
                    "nope",
                ),
                (
                    "unknown result format",
                    {"query": query, "result_format": "nope"},
                    "nope",
                ),
                (
                    "result format that is not a string",
                    {"query": query, "result_format": 1},
                    "result_format",
                ),
                (
                    "data graphs that are not an array",
                    {"query": query, "data_graphs": {}},
                    "data_graphs",
                ),
                (
                    "CONSTRUCT query",
                    {"query": "CONSTRUCT WHERE { ?s ?p ?o }", "data_graphs": [ANIMALS]},
                    "Graph",
                ),
                (
                    "FROM with no file",
                    {"query": f"SELECT * FROM <file://{missing}> WHERE {{ ?s ?p ?o }}"},
                    "No such file",
                ),
            ]
            for name, graph, text in (
                ("data graph that is not an object", 5, "object"),
                ("data graph with no uri", {"type": "background"}, "uri"),
                ("data graph with empty uri", dict(ANIMALS, uri=""), "uri"),
                ("data graph with no type", {"uri": "../data/animals.nt"}, "type"),
                ("data graph with unknown type", dict(ANIMALS, type="nope"), "type"),
                ("named data graph with no name", dict(ANIMALS, type="named"), "name"),
                ("unknown data format", dict(ANIMALS, format="nope"), "nope"),
                ("missing file", dict(ANIMALS, uri=missing), "No such file"),
                (
                    "missing file URI",
                    dict(ANIMALS, uri="file://" + missing),
                    "No such file",
                ),
                ("directory", dict(ANIMALS, uri=directory), directory),
                # The rest of the text depends on the WWW library in Raptor
                (
                    "URI that is not a file",
                    dict(ANIMALS, uri="nope:x"),
                    "Query execution failed\n",
                ),
                ("data with a syntax error", bad, "bad.nt: line 2"),
                # Raptor before 2.0.17 quotes only the first byte of the character
                (
                    "data error with a non-ASCII character",
                    utf8,
                    ("Saw '?'", "Saw 'é'"),
                ),
                ("data with many errors", many, "More errors not shown: 40"),
            ):
                tests.append((name, {"query": query, "data_graphs": [graph]}, text))

            for name, arguments, text in tests:
                response = self.send_request(self.execute_request(7, **arguments))
                result = (response or {}).get("result")
                if not result or result.get("isError") is not True:
                    print(f"  ❌ Expected a tool error for {name}, got {response}")
                    return False
                texts = text if isinstance(text, tuple) else (text,)
                if not any(t in result["content"][0]["text"] for t in texts):
                    print(f"  ❌ No {text!r} in error for {name}: {result}")
                    return False

        # An error must not be in the reply to a later request
        response = self.send_request(
            self.execute_request(8, query=query, data_graphs=[ANIMALS])
        )
        if not response or response["result"].get("isError") is not False:
            print(f"  ❌ Error kept for the next request: {response}")
            return False

        print(f"  ✅ tool errors working - {len(tests)} requests")
        return True

    def test_before_initialize(self) -> bool:
        """Test requests with no _meta that are not after initialize"""
        print("Testing requests before initialize...")

        request = {"jsonrpc": "2.0", "method": "tools/list", "id": 1}
        if not self.expect_error("tools/list", request, -32602, 1):
            return False

        response = self.send_request({"jsonrpc": "2.0", "method": "ping", "id": 2})
        if not response or response.get("result") != {}:
            print(f"  ❌ Invalid ping response: {response}")
            return False

        print("  ✅ requests before initialize working")
        return True

    def test_meta(self) -> bool:
        """Test the checks of _meta"""
        print("Testing _meta...")

        good = {META_VERSION: MODERN_VERSION, META_CAPABILITIES: {}}
        # Description, _meta, expected error code
        tests = [
            ("empty _meta", {}, -32602),
            ("_meta that is not an object", 1, -32602),
            ("no version", {META_CAPABILITIES: {}}, -32602),
            ("version that is not a string", dict(good, **{META_VERSION: 1}), -32602),
            ("no capabilities", {META_VERSION: MODERN_VERSION}, -32602),
            (
                "capabilities that are not an object",
                dict(good, **{META_CAPABILITIES: []}),
                -32602,
            ),
            ("unknown version", dict(good, **{META_VERSION: '1900"'}), -32022),
            # This revision is only for clients that use initialize
            ("older version", dict(good, **{META_VERSION: LEGACY_VERSION}), -32022),
        ]
        for method in ("server/discover", "tools/list"):
            for name, meta, code in tests:
                request = {
                    "jsonrpc": "2.0",
                    "method": method,
                    "params": {"_meta": meta},
                    "id": 1,
                }
                error = self.expect_error(name, request, code, 1)
                if not error:
                    return False
                if code == -32022 and error.get("data") != {
                    "supported": [MODERN_VERSION],
                    "requested": meta[META_VERSION],
                }:
                    print(f"  ❌ Invalid data for {name}: {error}")
                    return False

        # A string is sent with no _meta added
        request = '{"jsonrpc":"2.0","method":"server/discover","id":1}'
        if not self.expect_error("no params", request, -32602, 1):
            return False

        for method in ("initialize", "ping"):
            request = {"jsonrpc": "2.0", "method": method, "id": 1}
            if not self.expect_error(method, request, -32601, 1):
                return False

        print("  ✅ _meta working")
        return True

    def test_discover(self) -> bool:
        """Test the server/discover method"""
        print("Testing server/discover...")

        request = {"jsonrpc": "2.0", "method": "server/discover", "id": 1}
        response = self.send_request(request)
        result = (response or {}).get("result", {})
        if (
            result.get("supportedVersions") != [MODERN_VERSION]
            or "tools" not in result.get("capabilities", {})
            or not result.get("instructions")
        ):
            print(f"  ❌ Invalid server/discover response: {response}")
            return False

        print("  ✅ server/discover working")
        return True

    def test_mixed_clients(self) -> bool:
        """Test that initialize does not change requests with _meta"""
        print("Testing both kinds of request in one process...")

        request = {"jsonrpc": "2.0", "method": "tools/list", "id": 1}
        try:
            # send_request() checks the members for each version
            for version in (MODERN_VERSION, LEGACY_VERSION, MODERN_VERSION):
                self.version = version
                response = self.send_request(request)
                if not response or "result" not in response:
                    print(f"  ❌ No valid {version} response: {response}")
                    return False
        finally:
            self.version = LEGACY_VERSION

        print("  ✅ both kinds of request working")
        return True

    def test_notifications(self) -> bool:
        """Test that notifications get no response"""
        print("Testing notifications...")

        for method in ("notifications/initialized", "notifications/unknown"):
            notification = {"jsonrpc": "2.0", "method": method}
            self.server_process.stdin.write(json.dumps(notification) + "\n")

        # Any response to a notification would be read here and have another id
        response = self.send_request(
            {"jsonrpc": "2.0", "method": "tools/list", "id": 8}
        )
        if not response or "result" not in response:
            print("  ❌ Notification got a response")
            return False

        print("  ✅ notifications working")
        return True

    def test_long_messages(self) -> bool:
        """Test a long request that has a long response"""
        print("Testing long messages...")

        literal = "x" * 200000
        query = 'SELECT ?long WHERE { ?s ?p ?o BIND("%s" AS ?long) } LIMIT 1' % literal
        request = self.execute_request(
            9, query=query, data_graphs=[ANIMALS], result_format="csv"
        )
        response = self.send_request(request)
        if not response or "result" not in response:
            print("  ❌ No valid response to a long request")
            return False

        if literal not in response["result"]["structuredContent"]["output"]:
            print("  ❌ Long response is not complete")
            return False

        print("  ✅ long messages working")
        return True

    def test_limits(self) -> bool:
        """Test requests at and over the size and depth limits"""
        print("Testing limits...")

        max_size = 16 * 1024 * 1024
        max_depth = 128

        def request(value: str) -> str:
            # value is inside 3 objects
            return (
                '{"jsonrpc":"2.0","id":1,"method":"tools/call","params":'
                '{"name":"list_formats","arguments":{"x":%s}}}' % value
            )

        def arrays(count: int) -> str:
            return "[" * count + "]" * count

        def objects(count: int) -> str:
            return '{"a":' * count + "1" + "}" * count

        deep = 1000000
        for name, text in (
            ("arrays one too deep", request(arrays(max_depth - 2))),
            ("objects one too deep", request(objects(max_depth - 2))),
            ("very deep arrays", arrays(deep)),
            ("very deep objects", objects(deep)),
            ("very deep arrays that do not end", "[" * deep),
            # YAJL allows comments
            ("very deep arrays after a comment", '/*"*/' + arrays(deep)),
            ("request one byte too long", " " * (max_size + 1)),
        ):
            if not self.expect_error(name, text, -32600, None):
                return False

        def call(value: Any) -> Dict[str, Any]:
            return {
                "jsonrpc": "2.0",
                "method": "tools/call",
                "params": {"name": "list_formats", "arguments": {"x": value}},
                "id": 1,
            }

        # Without the newline, and with the _meta that send_request() adds
        empty = call("")
        if self.version == MODERN_VERSION:
            empty = self.add_meta(empty)
        padding = max_size - len(json.dumps(empty))

        # These also test that the server still works after the errors
        for name, value in (
            ("arrays at the limit", json.loads(arrays(max_depth - 3))),
            ("brackets in a string", '"' + "[{" * max_depth),
            ("arrays side by side", [[]] * (max_depth * 2)),
            ("request at the size limit", "x" * padding),
        ):
            response = self.send_request(call(value))
            if not response or "result" not in response:
                print(f"  ❌ No valid response for {name}")
                return False

        print("  ✅ limits working")
        return True

    def test_initialize(self) -> bool:
        """Test the initialize method"""
        print("Testing initialize...")

        # Requested version, expected version.  The last is used from here on.
        tests = [
            (None, LEGACY_VERSION),
            ("nope", LEGACY_VERSION),
            ("1.0", LEGACY_VERSION),
            (MODERN_VERSION, LEGACY_VERSION),
            ("2024-11-05", "2024-11-05"),
            # This needs JSON-RPC batches, which the server does not have
            ("2025-03-26", "2024-11-05"),
            ("2025-06-18", "2025-06-18"),
            (LEGACY_VERSION, LEGACY_VERSION),
        ]
        for requested, expected in tests:
            request = {"jsonrpc": "2.0", "method": "initialize", "id": 1}
            if requested:
                request["params"] = {
                    "protocolVersion": requested,
                    "capabilities": {},
                    "clientInfo": {"name": "test", "version": "1"},
                }

            response = self.send_request(request)
            result = (response or {}).get("result", {})
            if result.get("protocolVersion") != expected:
                print(f"  ❌ Expected {expected} for {requested}, got {response}")
                return False

            # The server never sends a notification that the list changed
            if result.get("capabilities") != {"tools": {"listChanged": False}}:
                print(f"  ❌ Invalid capabilities: {result}")
                return False

            if not result.get("serverInfo", {}).get("name"):
                print(f"  ❌ Missing serverInfo: {result}")
                return False

        print(f"  ✅ initialize working - {len(tests)} requests")
        return True

    def test_older_initialize(self) -> bool:
        """Test starting with an older revision, which later tests then use"""
        print(f"Testing initialize for {self.version}...")

        request = {
            "jsonrpc": "2.0",
            "method": "initialize",
            "params": {
                "protocolVersion": self.version,
                "capabilities": {},
                "clientInfo": {"name": "test", "version": "1"},
            },
            "id": 1,
        }
        response = self.send_request(request)
        result = (response or {}).get("result", {})
        if result.get("protocolVersion") != self.version:
            print(f"  ❌ Expected {self.version}, got {response}")
            return False

        notification = {"jsonrpc": "2.0", "method": "notifications/initialized"}
        self.server_process.stdin.write(json.dumps(notification) + "\n")

        response = self.send_request({"jsonrpc": "2.0", "method": "ping", "id": 2})
        if not response or response.get("result") != {}:
            print(f"  ❌ Invalid ping response: {response}")
            return False

        print("  ✅ initialize working")
        return True

    def test_tools_list(self) -> bool:
        """Test the tools/list method"""
        print("Testing tools/list...")

        request = {"jsonrpc": "2.0", "method": "tools/list", "id": 1}

        response = self.send_request(request)
        if not response:
            print("  ❌ No response received")
            return False

        # Check basic structure
        if "jsonrpc" not in response or "result" not in response:
            print("  ❌ Invalid JSON-RPC response structure")
            return False

        if "tools" not in response["result"]:
            print("  ❌ Missing tools in result")
            return False

        tools = response["result"]["tools"]
        expected_tools = [
            "execute_sparql_query",
            "validate_sparql_query",
            "list_formats",
        ]

        for tool_name in expected_tools:
            if not any(tool["name"] == tool_name for tool in tools):
                print(f"  ❌ Missing expected tool: {tool_name}")
                return False

        schema = tools[0]["inputSchema"]
        if (
            schema["required"] != ["query"]
            or schema["properties"]["data_graphs"]["items"]["required"]
            != ["uri", "type"]
        ):
            print(f"  ❌ Invalid input schema: {schema}")
            return False

        print(f"  ✅ tools/list working - found {len(tools)} tools")
        return True

    def test_list_formats(self) -> bool:
        """Test the list_formats tool"""
        print("Testing list_formats...")

        request = {
            "jsonrpc": "2.0",
            "method": "tools/call",
            "params": {"name": "list_formats", "arguments": {}},
            "id": 1,
        }

        response = self.send_request(request)
        if not response:
            print("  ❌ No response received")
            return False

        # Check basic structure
        if "jsonrpc" not in response or "result" not in response:
            print("  ❌ Invalid JSON-RPC response structure")
            return False

        if "structuredContent" not in response["result"]:
            print("  ❌ Missing structuredContent in result")
            return False
        result = response["result"]["structuredContent"]
        required_fields = ["rdf_formats", "result_formats", "query_languages"]

        for field in required_fields:
            if field not in result:
                print(f"  ❌ Missing field: {field}")
                return False

        if (
            not isinstance(result["rdf_formats"], list)
            or len(result["rdf_formats"]) == 0
        ):
            print("  ❌ No RDF formats returned")
            return False

        if (
            not isinstance(result["result_formats"], list)
            or len(result["result_formats"]) == 0
        ):
            print("  ❌ No result formats returned")
            return False

        print(
            f"  ✅ list_formats working - {len(result['rdf_formats'])} RDF formats, {len(result['result_formats'])} result formats"
        )
        return True

    def test_validate_sparql_query(self) -> bool:
        """Test the validate_sparql_query tool"""
        print("Testing validate_sparql_query...")

        # Test valid query
        request = {
            "jsonrpc": "2.0",
            "method": "tools/call",
            "params": {
                "name": "validate_sparql_query",
                "arguments": {"query": "SELECT ?s ?p ?o WHERE { ?s ?p ?o }"},
            },
            "id": 1,
        }

        response = self.send_request(request)
        if not response:
            print("  ❌ No response received")
            return False

        # Check basic structure
        if "jsonrpc" not in response or "result" not in response:
            print("  ❌ Invalid JSON-RPC response structure")
            return False

        if "structuredContent" not in response["result"]:
            print("  ❌ Missing structuredContent in result")
            return False
        result = response["result"]["structuredContent"]
        if "valid" not in result or not result["valid"]:
            print("  ❌ Valid query marked as invalid")
            return False

        if "query_type" not in result:
            print("  ❌ Missing query_type in result")
            return False

        # An invalid query is a result of this tool and not an error
        for query, text in (
            ("SELECT", "syntax error"),
            ("ASK {\n ?s ex:p ?o }", 'line 2: The namespace prefix in "ex:p"'),
        ):
            request["params"]["arguments"] = {"query": query}
            response = self.send_request(request)
            if not response or response["result"].get("isError") is not False:
                print(f"  ❌ Invalid response for invalid query: {response}")
                return False
            content = response["result"]["structuredContent"]
            if content["valid"] or text not in content["errors"][0]["message"]:
                print(f"  ❌ No {text!r} in result for invalid query: {content}")
                return False

        # Arguments that are not valid are an error
        for arguments in (
            {},
            {"query": 1},
            {"query": "ASK {}", "query_language": "nope"},
        ):
            request["params"]["arguments"] = arguments
            response = self.send_request(request)
            if not response or response["result"].get("isError") is not True:
                print(f"  ❌ Expected a tool error, got {response}")
                return False

        print(
            f"  ✅ validate_sparql_query working - query type: {result['query_type']}"
        )
        return True

    def test_execute_sparql_query(self) -> bool:
        """Test the execute_sparql_query tool"""
        print("Testing execute_sparql_query...")

        request = {
            "jsonrpc": "2.0",
            "method": "tools/call",
            "params": {
                "name": "execute_sparql_query",
                "arguments": {
                    "query": "SELECT * WHERE { ?s ?p ?o } LIMIT 2",
                    "data_graphs": [ANIMALS],
                    "result_format": "json",
                },
            },
            "id": 1,
        }

        response = self.send_request(request)
        if not response:
            print("  ❌ No response received")
            return False

        # Check basic structure
        if "jsonrpc" not in response or "result" not in response:
            print("  ❌ Invalid JSON-RPC response structure")
            return False

        if "structuredContent" not in response["result"]:
            print("  ❌ Missing structuredContent in result")
            return False
        result = response["result"]["structuredContent"]
        if "output" not in result or "format" not in result:
            print("  ❌ Missing output or format in result")
            return False

        # Try to parse the output as JSON to verify it's valid
        try:
            output_json = json.loads(result["output"])
            if "head" not in output_json or "results" not in output_json:
                print("  ❌ Invalid SPARQL results format")
                return False
        except json.JSONDecodeError:
            print("  ❌ Output is not valid JSON")
            return False

        print(f"  ✅ execute_sparql_query working - format: {result['format']}")
        return True

    def run_tests(self, version: str, tests) -> int:
        """Run tests with a new server and return the number that passed"""
        print(f"Revision {version}")
        print("=" * 50)

        self.version = version
        if not self.start_server():
            print("❌ Failed to start server")
            return 0

        passed = 0
        try:
            for test in tests:
                try:
                    if test():
                        passed += 1
                    else:
                        print("  ❌ Test failed")
                except Exception as e:
                    print(f"  💥 Test crashed with error: {e!r}")
                print()
        finally:
            self.stop_server()

        return passed

    def run_all_tests(self) -> bool:
        """Run all tests and return overall success"""
        print("🚀 Starting MCP Server Smoke Tests")

        common_tests = [
            self.test_tools_list,
            self.test_list_formats,
            self.test_validate_sparql_query,
            self.test_execute_sparql_query,
            self.test_ids,
            self.test_errors,
            self.test_tool_errors,
            self.test_notifications,
            self.test_long_messages,
            self.test_limits,
        ]
        legacy_tests = [
            self.test_before_initialize,
            self.test_initialize,
            *common_tests,
            self.test_mixed_clients,
        ]
        older_tests = [self.test_older_initialize, *common_tests]
        modern_tests = [self.test_discover, self.test_meta, *common_tests]

        passed = self.run_tests(LEGACY_VERSION, legacy_tests)
        for version in OLDER_VERSIONS:
            passed += self.run_tests(version, older_tests)
        passed += self.run_tests(MODERN_VERSION, modern_tests)
        total = len(legacy_tests) + len(modern_tests)
        total += len(older_tests) * len(OLDER_VERSIONS)

        print("=" * 50)
        print(f"📊 Test Results: {passed}/{total} tests passed")
        if self.checker:
            print(f"Checked {self.checker.count} messages against JSON Schemas")
        else:
            print("Skipped JSON Schema checks: no schema directory given")

        if passed == total:
            print("🎉 All tests passed! MCP server is working correctly.")
            return True

        print("⚠️  Some tests failed. Check the output above for details.")
        return False


def main():
    """Main entry point"""
    server_path = sys.argv[1] if len(sys.argv) > 1 else "./rasqal-mcp-server"
    checker = SchemaChecker(sys.argv[2]) if len(sys.argv) > 2 else None

    tester = MCPServerTester(server_path, checker)
    success = tester.run_all_tests()

    sys.exit(0 if success else 1)


if __name__ == "__main__":
    main()
