# SRJ SELECT reader benchmark

For [issue #84](https://github.com/dajobe/rasqal/issues/84), keep the offset
optimization for its lower peak memory on large, dense header-first documents.
With 800,000 bound values it saved 20.5 MiB (12%) and the full read took 9% less
time. First row latency increased 10% because column lookup moved into the
parser. Results-first inputs still need the original name queue and serve as a
control for timing variability.

A second run with seven repetitions and alternating build order saved 20.4 MiB
on the same input. First row latency rose 17% and full read time fell 4.5%. For
10,000 dense rows with 16 columns, the first run showed a 27% increase in full
read time and the second showed a 6% decrease. Treat the timing for that case as
inconclusive. With 50,000 sparse rows and 16 columns, peak memory increased by
about 0.8 MiB in both runs.

Both implementations validate the entire document before returning a row. This
catches trailing garbage. Neither streams rows during parsing. The public
formatter drains the rowsource before returning, so the full read is the more
relevant timing for that caller.

## Reproduction

Use the commit titled `Added a checked SRJ SELECT reader benchmark` as the
baseline and `Reduced retained binding names for header-first SRJ results` for
the offset implementation. Build them in separate Linux checkouts with
submodules initialized, Raptor and YAJL installed. From the root of each
checkout, run `./autogen.sh && make -j8 benchmarks`. Set BASE and NEW to the
respective absolute checkout paths and choose an available CPU. The benchmark
selects SRJ explicitly, bypassing format recognition.

```bash
set -e
for repeat in 1 2 3 4 5; do
  for rows in 10000 50000; do
    for cols in 4 16; do
      for stride in 1 8; do
        for order in head results; do
          for build in "$BASE" "$NEW"; do
            printf '%s,' "$build"
            LD_LIBRARY_PATH="$build/src/.libs" taskset -c 2 \
              "$NEW/tests/performance/.libs/srj_benchmark" "$rows" "$cols" "$stride" "$order"
          done
        done
      done
    done
  done
done
```

Each process generates a temporary file before timing. Stride 1 binds every
column. Stride 8 binds 12.5% of cells, rotating by row and leaving half the
four-column rows empty. Binding keys run in reverse column order. The reader
retains returned rows until EOF, then checks the column names, row count,
literal types and row-column strings, and every unbound cell. A failed check
exits nonzero without printing measurements.

CSV fields after the build path are rows, columns, stride, first member,
milliseconds through first row, milliseconds through EOF and peak RSS in KiB.
Both monotonic timings start before rowsource construction. Linux getrusage
measures the whole process through EOF, including setup, the parser queue and
retained rows. It does not isolate heap allocations.

## Measurements

Medians of five successful runs per cell on Linux x86-64, Intel i5-13500T, GCC
14.2.0 with -g -O2, Raptor 2.0.16 and YAJL 2.1.0. Runs alternated baseline then
offsets on CPU 2. The machine was shared and small timing differences should be
treated as noise. The fixtures use short names and plain literals only.

| Rows  | Columns | Stride | First   | Base first ms | Base EOF ms | Base KiB | New first ms | New EOF ms | New KiB |
|:------|:--------|:-------|:--------|:--------------|:------------|:---------|:-------------|:-----------|:--------|
| 10000 | 4       | 1      | head    | 17.9          | 20.7        | 22572    | 18.9         | 20.6       | 22056   |
| 10000 | 4       | 1      | results | 18.8          | 21.8        | 22560    | 19.0         | 21.9       | 22636   |
| 10000 | 4       | 8      | head    | 2.9           | 4.3         | 16924    | 3.0          | 4.1        | 16844   |
| 10000 | 4       | 8      | results | 2.8           | 4.1         | 16920    | 2.9          | 4.3        | 17044   |
| 10000 | 16      | 1      | head    | 76.7          | 100.4       | 46472    | 119.1        | 127.4      | 42332   |
| 10000 | 16      | 1      | results | 80.8          | 106.2       | 46464    | 87.0         | 112.2      | 46548   |
| 10000 | 16      | 8      | head    | 10.5          | 14.5        | 20188    | 13.4         | 15.8       | 20364   |
| 10000 | 16      | 8      | results | 10.6          | 14.5        | 20180    | 10.6         | 14.5       | 20192   |
| 50000 | 4       | 1      | head    | 101.1         | 117.8       | 52868    | 103.6        | 113.1      | 50588   |
| 50000 | 4       | 1      | results | 98.5          | 114.1       | 52900    | 94.0         | 108.9      | 52932   |
| 50000 | 4       | 8      | head    | 12.7          | 19.1        | 25048    | 13.1         | 18.2       | 24308   |
| 50000 | 4       | 8      | results | 12.7          | 18.9        | 25124    | 12.8         | 19.0       | 25184   |
| 50000 | 16      | 1      | head    | 351.1         | 457.2       | 172356   | 387.1        | 414.3      | 151408  |
| 50000 | 16      | 1      | results | 323.0         | 414.3       | 172352   | 329.2        | 427.5      | 172392  |
| 50000 | 16      | 8      | head    | 42.8          | 59.1        | 41128    | 48.1         | 56.6       | 41988   |
| 50000 | 16      | 8      | results | 41.5          | 57.1        | 41096    | 43.0         | 59.7       | 41152   |
