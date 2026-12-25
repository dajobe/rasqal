#!/bin/bash
#
# Build Raptor and install it into its own prefix for the CI workflows
#
# USAGE: install-raptor.sh stable|oldest|master
#
# stable is the last Raptor release. Update its version and checksum
# here after each Raptor release.
# oldest is the oldest release that Rasqal's configure.ac accepts.
# master is the current head of Raptor's master branch.
#
# Works outside the Rasqal checkout, because Rasqal's autogen.sh looks
# for every configure.ac below the current directory.

set -euo pipefail

STABLE_VERSION=2.0.16
STABLE_SHA256=089db78d7ac982354bdbf39d973baf09581e6904ac4c92a98c5caadb3de44680

OLDEST_VERSION=2.0.15
OLDEST_SHA256=ada7f0ba54787b33485d090d3d2680533520cd4426d2f7fb4782dd4a6a1480ed

usage="USAGE: $0 stable|oldest|master"
which=${1:?$usage}
work=${RUNNER_TEMP:-/tmp}
source_dir=$work/raptor-source
prefix=$work/raptor

rm -rf "$source_dir" "$prefix"
mkdir -p "$source_dir"

unpack_release() {
  local version=$1 sha256=$2
  local tarball=raptor2-$version.tar.gz

  curl --fail --silent --show-error --location --retry 3 \
    --output "$work/$tarball" \
    "https://download.librdf.org/source/$tarball"
  echo "$sha256  $work/$tarball" | sha256sum --check
  tar -xzf "$work/$tarball" -C "$source_dir" --strip-components=1
}

configure=./configure
case "$which" in
  stable)
    unpack_release "$STABLE_VERSION" "$STABLE_SHA256"
    ;;
  oldest)
    unpack_release "$OLDEST_VERSION" "$OLDEST_SHA256"
    ;;
  master)
    git clone --quiet --depth 1 --branch master --recurse-submodules \
      https://github.com/dajobe/raptor.git "$source_dir"
    echo "Raptor commit: $(git -C "$source_dir" rev-parse HEAD)"
    configure=./autogen.sh
    ;;
  *)
    echo "$usage" >&2
    exit 1
    ;;
esac

cd "$source_dir"
"$configure" --prefix="$prefix" --disable-gtk-doc
make -j"$(nproc)"
make install

# Let later steps find it
if test -n "${GITHUB_ENV:-}"; then
  echo "PKG_CONFIG_PATH=$prefix/lib/pkgconfig" >> "$GITHUB_ENV"
  echo "RAPTOR_PREFIX=$prefix" >> "$GITHUB_ENV"
fi
