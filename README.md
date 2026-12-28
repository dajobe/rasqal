# Rasqal RDF Query Library

[Dave Beckett](https://www.dajobe.org/)

## Overview

[Rasqal](https://librdf.org/rasqal/) is a C library for querying Resource
Description Framework (RDF) data with SPARQL. Use it to run a query against RDF
files, send a query to a SPARQL endpoint or add a query engine to an
application.

Rasqal uses [Raptor](https://librdf.org/raptor/) to parse RDF and indexes the
triples in memory as it reads them. Applications can also supply triples from
their own storage through the [C
API](https://librdf.org/rasqal/docs/api/index.html). The [Redland RDF
library](https://librdf.org/) uses this interface to run queries against a
Redland model.

## Run a query

The [roqet](https://librdf.org/rasqal/roqet.html) command runs SPARQL queries.
This example creates a small Turtle file and lists the names in alphabetical
order.

``` sh
printf '%s\n' '<urn:a> <urn:name> "Zoe" .' \
             '<urn:b> <urn:name> "Ada" .' > names.ttl
roqet -q -F turtle -D names.ttl -r csv \
  -e 'SELECT ?name WHERE { [] <urn:name> ?name } ORDER BY ?name' > actual.csv
cat actual.csv
```

The first line of the CSV output gives the variable name.

``` text
name
Ada
Zoe
```

Use `-D` for a default graph, `-G` for a named graph and `-r` to choose the
result format. Run `roqet -h` to see the formats available in your build.

Use [rasqal-compare](utils/rasqal-compare.1) to check the output against the
expected results. The `-o` option checks the row order as well. A match gives
exit status 0.

``` sh
printf '%s\n' name Ada Zoe > expected.csv
rasqal-compare -o -e expected.csv -a actual.csv
```

## SPARQL support

Rasqal supports [SPARQL 1.0](https://www.w3.org/TR/rdf-sparql-query/) and most
of [SPARQL 1.1 Query](https://www.w3.org/TR/sparql11-query/). The engine returns
variable bindings for `SELECT`, a boolean for `ASK` and an RDF graph for
`CONSTRUCT`.

- Use subqueries, `BIND` and `VALUES` to build and combine sets of bindings.
- Group results with `GROUP BY`, compute aggregates and filter groups with
  `HAVING`.
- Test for matches with `EXISTS` and `NOT EXISTS` or exclude solutions with
  `MINUS`.
- Use `SERVICE` to query a remote endpoint given by an IRI or a variable. The
  `noNet` feature disables network access for `SERVICE`.

Rasqal parses `DESCRIBE` but does not generate descriptions. Property paths and
inference are unsupported.

To parse [SPARQL 1.1 Update](https://www.w3.org/TR/sparql11-update/), select the
`sparql11-update` language. Use `rasqal_query_get_update_operation()` to inspect
each operation. The application is responsible for applying the changes to its
graph store.

Extensions include `EXPLAIN` syntax and the functions `CURRENT_DATETIME()`,
`FROM_UNIXTIME()` and `TO_UNIXTIME()`.

### Query result formats

Rasqal reads and writes variable bindings in SPARQL Results XML, CSV, TSV,
RDF/XML and Turtle. With YAJL it also reads and writes SPARQL Results JSON
(`srj`). The `json` writer works without YAJL. Other output formats include HTML
and plain text tables.

## Building Rasqal

Rasqal requires Raptor 2.0.15 or newer. Raptor 2.0.17 or newer is recommended.
See the [installation guide](INSTALL.html) for dependencies and build options.

To build from a [release archive](https://download.librdf.org/source/), unpack
it and run the following commands in the source directory. The archive includes
the generated parser and lexer. The test suite uses Python 3.

``` sh
./configure
make
make check
```

To build from [Git](https://github.com/dajobe/rasqal) with Autotools, install
Autoconf, Automake, Libtool, gtk-doc, Python 3, GNU Bison 3.4 or newer and Flex
2.6.4 or 2.7.3 or newer. The bootstrap script runs `configure` for you.

``` sh
git clone --recurse-submodules https://github.com/dajobe/rasqal.git
cd rasqal
./autogen.sh
make
make check
```

For a [CMake build](INSTALL.html), start from a clean source directory. CMake
3.17 or newer can build a release archive or a Git checkout with its submodules.
The Git build needs the same Python, Bison and Flex versions as above. On
Windows, use the generator for your version of Visual Studio.

``` sh
cmake -S . -B build-cmake -DCMAKE_BUILD_TYPE=Release
cmake --build build-cmake --config Release
(cd build-cmake && ctest -C Release --output-on-failure)
```

## Running many queries on one Turtle file

Rasqal's default Raptor triples source reads and parses a file-backed data graph
for each query execution. Copying a graph with
`rasqal_new_data_graph_from_data_graph()` shares the source description. Each
execution still has to build its own triples. Create a fresh query for each
different SPARQL string.

To parse once, use Rasqal through Redland's query API. The [query-model
example](https://github.com/dajobe/rasqal/blob/master/docs/query-model.c) loads
Turtle into an indexed in-memory model with `librdf_model_load()`. It runs each
SELECT against that model, consumes the bindings and frees the results and query
before starting the next query. The model and storage stay alive for the batch.
Allow memory for the triples and indexes. To see changes to the file, load a
fresh model.

With Redland development files and its Rasqal query backend installed, run these
commands from the Rasqal source directory. Redland is optional and the example
is built separately.

``` sh
cc -O2 docs/query-model.c -o query-model $(pkg-config --cflags --libs redland)
printf '%s\n' '<urn:s> <urn:p> <urn:o> .' > sample.ttl
./query-model sample.ttl 'SELECT ?o WHERE { <urn:s> <urn:p> ?o }' \
  'SELECT ?s WHERE { ?s <urn:p> <urn:o> }'
```

The first query prints `<urn:o>` and the second prints `<urn:s>`. Use SELECT
queries over the supplied default graph without FROM clauses. The output is for
inspection.

To measure the cost of rebuilding the same model, pass `--reload` before the
filename. This Python 3 example checks all 350 answers in each mode and reports
median wall time in seconds, including startup, loading, query execution and
output.

``` python
import statistics, subprocess, time
from pathlib import Path

Path("batch.ttl").write_text("".join(
    f"<urn:s{i}> <urn:p> <urn:o{i}> .\n" for i in range(1000)))
queries = [f"SELECT ?o WHERE {{ <urn:s{i}> <urn:p> ?o }}" for i in range(350)]
expected = "".join(f"Query {i+1}\n<urn:o{i}>\n" for i in range(350)).encode()
for options in (["--reload"], []):
    times = []
    for _ in range(5):
        start = time.perf_counter()
        command = ["./query-model", *options, "batch.ttl", *queries]
        output = subprocess.check_output(command)
        times.append(time.perf_counter() - start)
        assert output == expected
    print("reload" if options else "reuse", statistics.median(times))
```

## Documentation and support

- [Rasqal API reference](https://librdf.org/rasqal/docs/api/index.html)
- [News](https://librdf.org/rasqal/NEWS.html)
- [Release notes and API changes](https://librdf.org/rasqal/RELEASE.html)
- [Bug reports and feature requests](https://github.com/dajobe/rasqal/issues)
- [Redland mailing lists](https://librdf.org/lists/)

## License

Rasqal is free software. You may choose any one of the following
[licenses](https://librdf.org/rasqal/LICENSE.html).

- GNU Lesser General Public License 2.1 or later
- GNU General Public License 2.0 or later
- Apache License 2.0 or later

--------------------------------------------------------------------------------

Copyright (C) 2003-2026 [Dave Beckett](https://www.dajobe.org/)

Copyright (C) 2003-2005 [University of Bristol](https://www.bristol.ac.uk/)
