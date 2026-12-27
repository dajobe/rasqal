#!/bin/sh
# Stage seed files matching one or more filename patterns from a source tree
# into a flat destination directory, preserving path uniqueness.
#
# Usage: stage-seeds.sh SRC_DIR DEST_DIR PATTERN [PATTERN ...]

set -eu

if [ "$#" -lt 3 ]; then
  echo "Usage: $0 SRC_DIR DEST_DIR PATTERN [PATTERN ...]" >&2
  exit 1
fi

src_dir=${1%/}
dest_dir=$2
shift 2

rm -rf "$dest_dir"
mkdir -p "$dest_dir"

for pattern in "$@"; do
  find "$src_dir" -path "$src_dir/fuzz" -prune -o -type f -name "$pattern" -print | \
  while IFS= read -r file; do
    rel=${file#"$src_dir"/}
    flat=$(printf '%s' "$rel" | tr '/' '_')
    cp "$file" "$dest_dir/$flat"
  done
done
