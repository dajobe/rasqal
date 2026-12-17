# BIND Test Suite

This suite runs ten W3C SPARQL 1.1 BIND tests. All ten are required to pass. The
local [manifest](manifest.ttl) references queries, data and expected results in
the [W3C BIND directory](../sparql11-test-suite/bind/).

The `bind07` case checks that BIND expressions in separate UNION branches cannot
read a variable bound outside those branches. Both branches must preserve their
solutions with the target variable unbound.

Run the suite from the project root after building Rasqal.

```sh
make -C tests/sparql/bind check
```
