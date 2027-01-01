# Rasqal MCP Server

An example Model Context Protocol (MCP) server that demonstrates how to expose
SPARQL query capabilities to AI agents. This serves as both a practical learning
exercise for MCP protocol implementation and a working example of integrating
Rasqal with modern AI tooling.

## Purpose & Scope

This is designed as **educational example code** rather than a production
utility:

**Learning Objectives:**

* Understand MCP protocol implementation in C
* Explore Rasqal library integration patterns
* Demonstrate JSON-RPC over stdin/stdout patterns
* Show how to expose C libraries to AI agents

**Reference Value:**

* Template for other MCP servers in C
* Working example beyond simple demos
* Practical use of autotools, YAJL, and Rasqal stack

**Personal Utility:**

* All proposed tools would be genuinely useful for SPARQL development
* Local RDF file testing with AI assistance
* Query validation capabilities

## Implementation Approach

**Location: utils/ directory** as a reference implementation

**Rationale:**

* Educational focus - learning MCP protocol and Rasqal integration
* Self-contained example with clear documentation  
* No production concerns (performance, security, scalability)
* Focused on code clarity and educational value

**Code Sharing Strategy:**

* Reuse existing Rasqal/Raptor functionality directly
* Leverage `rasqal_cmdline_read_data_graph` from utils/
* Simple, readable implementation over optimization
* Well-commented code explaining MCP concepts

## Security

The server reads any local file and fetches any URL that a client names as a
data graph, with the access of the user running it. A query can also name them
with `FROM` and `FROM NAMED`. The client gets the query results, which can have
all of the data, or error text, which can quote the file. There is no list of
allowed locations, no other access control and no limit on how often tools are
called, so only use the server with clients and data locations that you trust.

## MCP Protocol Revisions

The server supports two ways of starting, in the same process:

* **2026-07-28**: There is no handshake. Each request has the keys
  `io.modelcontextprotocol/protocolVersion` and
  `io.modelcontextprotocol/clientCapabilities` in `_meta` in its `params`. The
  methods are `server/discover`, `tools/list` and `tools/call`.
* **2025-11-25, 2025-06-18 and 2024-11-05**: The client sends an `initialize`
  request first. The methods are `initialize`, `ping`, `tools/list` and
  `tools/call`.

The reply to `initialize` has the newest of those three revisions that is not
newer than the one requested, or 2025-11-25 if there is none. 2025-03-26 is not
supported since it requires JSON-RPC batches, so a client that requests it gets
2024-11-05.

A request with a protocol version in `_meta` is always handled as 2026-07-28,
even after `initialize`. A request with neither, such as `tools/list` on its
own, gets an error.

The server uses only stdin and stdout. It does not support HTTP, authorization,
prompts, resources, asking the client for input or cancelling a query.

### Errors

Problems with a request are JSON-RPC errors:

| Code     | Reason                                                              |
|:---------|:--------------------------------------------------------------------|
| `-32700` | The request is not JSON                                             |
| `-32600` | The request is not JSON-RPC 2.0, has no method or has an invalid id |
| `-32600` | The request is over one of the limits below                         |
| `-32601` | Unknown method                                                      |
| `-32602` | Unknown tool, or invalid `_meta` key, `arguments` or `cursor`       |
| `-32603` | Internal error such as being out of memory                          |
| `-32022` | Unsupported protocol version in `_meta`; `data` has those supported |

A request can be at most 16 MiB and can have at most 128 arrays and objects
inside each other. The error for a request over a limit has no id.

Problems that the caller of a tool may be able to correct are tool results with
`isError` set to true: invalid tool arguments, query syntax errors and data that
cannot be read or parsed. The text has the messages from Rasqal and Raptor, up
to 10 for a request, such as:

```text
Query parse error
line 1: The namespace prefix in "foaf:name" was not declared.
```

Data with a syntax error gives an error and not the results from the data before
it.

## MCP Server Capabilities

### Tools (AI-callable functions)

#### `execute_sparql_query`

Execute a SPARQL query against loaded data graphs.

Parameters:

* `query` (string): SPARQL query text
* `data_graphs` (array, optional): RDF data sources
  * `uri` (string): Data source URI/path
  * `format` (string, optional): RDF format (turtle, rdfxml, etc.)
  * `type` (string): "background" or "named"
  * `name` (string): Named graph URI, required if `type` is "named"
* `result_format` (string, optional): Output format (json, xml, csv, etc.)
* `query_language` (string, optional): Query language (sparql, defaults to
  sparql)

Returns:

* JSON SPARQL results format for SELECT/ASK queries
* An error for CONSTRUCT/DESCRIBE queries, which are not supported
* An error with the reason if the query fails

#### `validate_sparql_query`

Parse and validate SPARQL query syntax without execution.

Parameters:

* `query` (string): SPARQL query text
* `query_language` (string, optional): Query language

Returns:

* `valid` (boolean): Whether query is syntactically valid
* `errors` (array): Objects with a `message`, if the query is not valid. This is
  a result and not a tool error.
* `query_type` (string): SELECT/ASK, or CONSTRUCT for both CONSTRUCT and
  DESCRIBE
* `variables` (array): Query variables found (including SELECT * variables)

#### `list_formats`

List supported RDF input formats and result output formats with detailed
descriptions.

Returns:

* `rdf_formats` (array): Available RDF parsers with descriptions
  * `name` (string): Format identifier (e.g., "turtle", "rdfxml")
  * `description` (string): Human-readable description of the format
* `result_formats` (array): Available result serializers with descriptions
  * `name` (string): Format identifier (e.g., "json", "csv")
  * `description` (string): Human-readable description of the format
* `query_languages` (array): Supported query languages with descriptions
  * `name` (string): Language identifier (e.g., "sparql")
  * `description` (string): Human-readable description of the language

### Format Support

The server dynamically discovers all supported formats from the underlying
Raptor and Rasqal libraries:

1. RDF Input Formats
2. Result Output Formats
3. Query Languages

## Building

The MCP server needs YAJL.  It is not built by default or installed, so it has
to be built by name after Rasqal:

```bash
# From the top-level directory
./autogen.sh
./configure
make
make -C utils rasqal-mcp-server
```

The binary will be created as `utils/rasqal-mcp-server`.

## Usage

### Basic Usage

The MCP server communicates via stdin/stdout using JSON-RPC 2.0.  Each request
must be on a single line:

```bash
# Launch the server
./utils/rasqal-mcp-server

# Send a request (from another process)
echo '{"jsonrpc":"2.0","method":"tools/list","id":1,"params":{"_meta":{"io.modelcontextprotocol/protocolVersion":"2026-07-28","io.modelcontextprotocol/clientCapabilities":{}}}}' | ./utils/rasqal-mcp-server
```

### Command-Line Options

```bash
./utils/rasqal-mcp-server --help
```

Available options:

* `-h, --help`: Print help information and exit
* `-v, --version`: Print version information and exit
* `-q, --quiet`: Suppress non-error messages
* `-d, --debug`: Enable debug output
* `-l, --log-file FILE`: Write log output to file

### Testing with Example Data

```bash
# Test with a simple SPARQL query
echo '{
  "jsonrpc": "2.0",
  "method": "tools/call",
  "id": 1,
  "params": {
    "_meta": {
      "io.modelcontextprotocol/protocolVersion": "2026-07-28",
      "io.modelcontextprotocol/clientCapabilities": {}
    },
    "name": "execute_sparql_query",
    "arguments": {
      "query": "SELECT ?s ?p ?o WHERE { ?s ?p ?o } LIMIT 5",
      "data_graphs": [
        {"uri": "data/animals.nt", "format": "ntriples", "type": "background"}
      ],
      "result_format": "json"
    }
  }
}' | tr -d '\n' | ./utils/rasqal-mcp-server
```

### Format Discovery

```bash
# List all supported formats with detailed descriptions
echo '{"jsonrpc":"2.0","method":"tools/call","params":{"name":"list_formats","arguments":{},"_meta":{"io.modelcontextprotocol/protocolVersion":"2026-07-28","io.modelcontextprotocol/clientCapabilities":{}}},"id":1}' | ./utils/rasqal-mcp-server
```

### Manual Testing

You can test the server manually by running it and typing JSON-RPC requests:

```bash
./utils/rasqal-mcp-server
```

Then type requests like:

```json
{"jsonrpc":"2.0","method":"initialize","id":1,"params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"test","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}
{"jsonrpc":"2.0","method":"tools/list","id":2}
```

### Automated Tests

```bash
make -C utils test-mcp-server
```

This tests both ways of starting. To also check the messages against the
published JSON Schemas, install the Python `jsonschema` module and give the
`schema` directory of a checkout of the
[MCP specification](https://github.com/modelcontextprotocol/modelcontextprotocol):

```bash
make -C utils test-mcp-server MCP_SCHEMA_DIR=/path/to/modelcontextprotocol/schema
```

## Example Usage Scenarios

### Automated Testing

```json
{
  "tool": "execute_sparql_query",
  "parameters": {
    "query": "SELECT ?s ?p ?o WHERE { ?s ?p ?o } LIMIT 10",
    "data_graphs": [
      {"uri": "test-data.ttl", "format": "turtle", "type": "background"}
    ],
    "result_format": "json"
  }
}
```

### Query Development Assistance

```json
{
  "tool": "validate_sparql_query",
  "parameters": {
    "query": "SELECT ?name WHERE { ?person foaf:name ?name"
  }
}
```

## Implementation Status

### ✅ Completed Features

1. **MCP Server Framework**: JSON-RPC 2.0 over stdin/stdout, without batching
2. **Command-Line Interface**: Comprehensive option parsing and help system
3. **Tool Discovery**: `tools/list` method working correctly
4. **Enhanced Format Discovery**: Dynamic format detection with detailed
   descriptions
5. **SPARQL Execution**: Basic query execution with result formatting
6. **Query Validation**: Syntax checking, query type detection, and variable
   extraction
7. **Error Handling**: JSON-RPC errors for invalid requests, and tool results
   with the Rasqal error messages for failed tools
8. **Memory Management**: Clean resource handling and cleanup
9. **File Logging**: Comprehensive logging system with `--log-file` support
10. **MCP Protocol**: The methods for tools in the 2026-07-28 revision and in
    three older revisions that use `initialize`
11. **Enhanced Tool Responses**: Rich output with both content and
    structuredContent

### 🎯 Current Capabilities

* **Server Discovery**: Capabilities and instructions from `server/discover` or
  `initialize`
* **Tool Listing**: Complete tool catalog with input schemas (3 core tools)
* **Enhanced Format Discovery**: Real-time format detection with human-readable
  descriptions
* **SPARQL Execution**: Working query execution with multiple output formats
* **Query Validation**: Syntax checking, query type detection, and variable
  extraction for SELECT * queries
* **Error Reporting**: Error messages from Rasqal and Raptor with the line
  number where it is known
* **Command-Line Options**: Full CLI with help, version, and debugging support
* **File Logging**: Persistent logging with structured output and timestamps
* **MCP Revisions**: 2026-07-28, 2025-11-25, 2025-06-18 and 2024-11-05

## Benefits

1. **AI-Driven SPARQL Development**: Enable AI assistants to help write,
   validate, and test SPARQL queries
2. **Automated Testing Integration**: Seamless integration with AI-powered
   testing workflows
3. **Educational Tool**: AI tutors could use this to teach SPARQL interactively
4. **Quality Assurance**: Automated query validation in CI/CD pipelines via AI
   agents
5. **Rapid Prototyping**: Quick SPARQL experimentation with immediate feedback
6. **Rich Format Information**: Detailed descriptions help users choose
   appropriate formats
7. **Professional Output**: Enhanced tool responses provide better user
   experience

## Troubleshooting

### Common Issues

1. **Build failures**: Ensure YAJL is available and Rasqal is built with JSON
   support
2. **Runtime errors**: Check that data files exist and are readable
3. **Format errors**: Verify that input/output formats are supported

### Debug Mode

Compile Rasqal with `--enable-debug` on configure

You can also use the built-in debug option:

```bash
./utils/rasqal-mcp-server --debug
```

### Logging

Enable file logging for persistent debugging:

```bash
./utils/rasqal-mcp-server --log-file debug.log
```
