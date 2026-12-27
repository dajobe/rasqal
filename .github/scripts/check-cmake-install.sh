#!/bin/bash
# Check a CMake installation on Linux using only the installed files.
# Usage: check-cmake-install.sh PREFIX shared|static

set -euo pipefail

prefix=$(realpath "$1")
mode=$2
script_dir=$(cd "$(dirname "$0")" && pwd)
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT

flags=(--cflags --libs)
if [[ $mode == static ]]; then
  flags+=(--static)
fi

export PKG_CONFIG_PATH="$prefix/lib/pkgconfig${PKG_CONFIG_PATH:+:$PKG_CONFIG_PATH}"
test "$(pkg-config --variable=prefix rasqal)" = "$prefix"
raptor_libdir=$(pkg-config --variable=libdir raptor2)
export LD_LIBRARY_PATH="$prefix/lib:$raptor_libdir${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"

# shellcheck disable=SC2046
"${CC:-cc}" "$script_dir/check-cmake-install.c" \
  $(pkg-config "${flags[@]}" rasqal) -o "$scratch/client"
"$scratch/client"
"$prefix/bin/roqet" -q -r json -e 'ASK {}' |
  grep -E '"boolean"[[:space:]]*:[[:space:]]*true'
"$prefix/bin/rasqal-compare" --version
