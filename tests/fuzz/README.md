# Fuzz Targets

This directory contains libFuzzer harnesses for Rasqal query parsing and query
results readers.

## Harnesses

| Target                | Source           | Parser / Format             |
|:----------------------|:-----------------|:----------------------------|
| `fuzz_sparql`         | `fuzz_query.c`   | SPARQL 1.1 query and update |
| `fuzz_sparql10`       | `fuzz_query.c`   | SPARQL 1.0 query            |
| `fuzz_results_xml`    | `fuzz_results.c` | SPARQL XML results (`xml`)  |
| `fuzz_results_srj`    | `fuzz_results.c` | SPARQL JSON results (`srj`) |
| `fuzz_results_csv`    | `fuzz_results.c` | CSV results (`csv`)         |
| `fuzz_results_tsv`    | `fuzz_results.c` | TSV results (`tsv`)         |
| `fuzz_results_rdfxml` | `fuzz_results.c` | RDF/XML results (`rdfxml`)  |
| `fuzz_results_turtle` | `fuzz_results.c` | Turtle results (`turtle`)   |

`fuzz_results_srj` is built only when libyajl is available and SRJ support is
enabled.

`fuzz_query.c` prepares each input query with `RASQAL_FEATURE_NO_NET` set and,
when preparation succeeds, serializes the prepared query back out with
`rasqal_query_write()`. Queries are not executed.

`fuzz_results.c` reads each input as bindings results via
`rasqal_query_results_formatter_read()` and, when reading succeeds, writes the
results back out with `rasqal_query_results_formatter_write()`. Targets for
formats that support boolean results (`xml`, `srj`) also read each input as
boolean results.

## Requirements

- Clang with libFuzzer (compiler-rt) and sanitizers (ASan/UBSan).

### Linux

- **Debian/Ubuntu**: `apt install clang libfuzzer-<VERSION>-dev` (for example,
  `libfuzzer-19-dev`)
- **Fedora**: `dnf install clang compiler-rt`

Verify that libFuzzer links:

```sh
printf '%s\n' \
  '#include <stdint.h>' \
  '#include <stddef.h>' \
  'int LLVMFuzzerTestOneInput(const uint8_t *d, size_t s) { (void)d; (void)s; return 0; }' \
  | clang -fsanitize=fuzzer -x c - -o /tmp/ftest && echo OK || echo FAILED
```

### macOS

Apple Xcode/CLT clang does not ship libFuzzer. Install LLVM via Homebrew and use
its clang:

```sh
brew install llvm
export CC=/opt/homebrew/opt/llvm/bin/clang
```

## Build

Compile `librasqal` itself with `-fsanitize=fuzzer-no-link` so libFuzzer gets
coverage feedback from the library internals, not only the harness. Pass
`--enable-release` when building from git (`autogen.sh` enables maintainer mode,
which otherwise strips `-O*` from `CFLAGS`).

### Linux

```sh
CC=clang \
CFLAGS="-fsanitize=fuzzer-no-link,address,undefined -fno-sanitize=function \
  -fno-omit-frame-pointer -O1 -g" \
LDFLAGS="-fsanitize=address,undefined" \
FUZZ_CFLAGS="-fsanitize=fuzzer,address,undefined -fno-sanitize=function \
  -fno-omit-frame-pointer -O1 -g" \
FUZZ_LDFLAGS="-fsanitize=fuzzer,address,undefined" \
  ./autogen.sh --disable-gtk-doc --enable-release --enable-fuzzing
make
make -C tests/fuzz
```

### macOS (Homebrew LLVM)

```sh
CC=/opt/homebrew/opt/llvm/bin/clang \
CFLAGS="-fsanitize=fuzzer-no-link,address,undefined -fno-sanitize=function \
  -fno-omit-frame-pointer -O1 -g" \
LDFLAGS="-fsanitize=address,undefined" \
FUZZ_CFLAGS="-fsanitize=fuzzer,address,undefined -fno-sanitize=function \
  -fno-omit-frame-pointer -O1 -g" \
FUZZ_LDFLAGS="-fsanitize=fuzzer,address,undefined \
  -Wl,-rpath,/opt/homebrew/opt/llvm/lib/c++ \
  /opt/homebrew/opt/llvm/lib/c++/libc++.1.dylib \
  /opt/homebrew/opt/llvm/lib/c++/libc++abi.1.dylib" \
  ./autogen.sh --disable-gtk-doc --enable-release --enable-fuzzing
make
make -C tests/fuzz
```

## Run

Use the make targets (each stages seeds by file extension into `seeds/` and runs
from its own `logs/<target>/` directory):

```sh
ASAN_OPTIONS=detect_leaks=1:halt_on_error=1:abort_on_error=1 \
UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 \
  make -C tests/fuzz fuzz-sparql
```

Available make targets: `fuzz-sparql`, `fuzz-sparql10`, `fuzz-results-xml`,
`fuzz-results-srj`, `fuzz-results-csv`, `fuzz-results-tsv`,
`fuzz-results-rdfxml`, `fuzz-results-turtle`.

Override defaults on the make command line as needed:

```sh
make -C tests/fuzz fuzz-sparql FUZZ_TIME=600 FUZZ_WORKERS=4 FUZZ_MAX_LEN=4096
```

`FUZZ_WORKERS=0` runs a single job in the foreground with its output on the
terminal, as the CI smoke test does.

The libFuzzer options are defined once, in the `fuzz-run` rule in `Makefile.am`.
To add a target, add its program and a `fuzz-<name>` rule that calls `fuzz-run`.

## Run tips

- libFuzzer writes new corpus entries to the **first** corpus directory listed.
  Keep `corpus/<target>` first so new inputs do not modify staged seeds or test
  suite files.
- Reproduce a single crash: `./tests/fuzz/fuzz_sparql
  tests/fuzz/artifacts/sparql/crash-*`
- Minimize a crashing input: `./tests/fuzz/fuzz_sparql -minimize_crash=1
  -max_total_time=60 -exact_artifact_path=minimized crash-*`
- Harnesses are linked statically against `librasqal.la` so they always test the
  build tree's library rather than an installed copy.
- `corpus/`, `artifacts/`, `logs/`, and `seeds/` are gitignored and excluded
  from `make dist`.
