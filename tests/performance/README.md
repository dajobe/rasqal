# Rasqal performance benchmarks

These programs measure Rasqal performance on repeatable workloads. They check
their results before reporting measurements. They have no timing thresholds and
are excluded from regular builds, `make check` and installation.

## Build and run

From the root of a configured build tree, run

```sh
make benchmarks
tests/performance/reuse_benchmark 50000
tests/performance/srj_benchmark 10000 16 1 head
tests/performance/srj_benchmark 10000 16 8 results
```

`make benchmarks` builds Rasqal and the available benchmarks. Run each benchmark
separately. The SRJ reader benchmark uses Linux memory accounting and requires
Rasqal built with YAJL. The build skips it if YAJL is unavailable.

## Prepared query reuse

Pass a positive execution count per mode. The benchmark prepares a SELECT for
every execution, then repeats the same workload with one prepared query. It
reports CPU seconds for each mode after both runs pass their checks.

Both modes cycle through the engine test's four in-memory datasets. Choose a
multiple of four to visit them equally often. Timings include preparing the
query, attaching and parsing fresh default and named graphs, checking each
binding and releasing the results. The small datasets make preparation costs
easier to see. Larger datasets may spend more time parsing triples.

## SRJ reader

The arguments select the row count, column count, binding stride and first JSON
member. The examples read 10,000 rows with 16 columns. The first binds every
cell and puts the header first. The second binds one cell in eight and puts the
results first.

Each successful run prints one CSV record with the four input parameters,
milliseconds to the first row, milliseconds to the end of input and peak
resident memory in KiB. A failed validation returns a nonzero exit status.

See [SRJ benchmark measurements](SRJ-BENCHMARK.md) for the comparison procedure,
workloads and interpretation of the results.

## Adding a benchmark

Register the program in `EXTRA_PROGRAMS` in this directory's `Makefile.am`. Keep
fixture generation outside the timed section, verify the output and document the
workload, dependencies and units here. Include any separate report in
`EXTRA_DIST` so it ships with the source.
