#!/usr/bin/env bash
# Extract the SIGFM matcher sources from the 0002 driver patch into ./src so the
# offline benchmark can build against the exact code that ships in the driver.
#
# The driver lives upstream as a libfprint patch (../0002-goodixgm168sigfm-
# matching-driver.patch); its files are new-file additions, so we slice each one
# out of the patch rather than keeping a second copy in the repo (which would
# drift). Re-run after editing the patch.
set -euo pipefail

here=$(cd "$(dirname "$0")" && pwd)
patch=${1:-"$here/../0002-goodixgm168sigfm-matching-driver.patch"}
out="$here/src"

if [[ ! -f "$patch" ]]; then
  echo "patch not found: $patch" >&2
  exit 1
fi

# Files the benchmark needs (preprocessing + SIFT matcher + gallery engine).
files=(
  goodix_gm168_pp.c
  goodix_gm168_pp.h
  sigfm.cpp
  sigfm.hpp
  sigfm_engine.cpp
  sigfm_engine.h
  img-info.hpp
  binary.hpp
)

mkdir -p "$out"
base=libfprint/drivers/goodixgm168sigfm

for f in "${files[@]}"; do
  awk -v target="$base/$f" '
    # Enter the block for our file at its "+++ w/<path>" header.
    $1 == "+++" && $2 == "w/" target { inblk=1; started=0; next }
    inblk && /^diff --git / { inblk=0 }           # next file ends the block
    inblk && /^@@/          { started=1; next }    # first hunk header; body follows
    inblk && started {
      if (substr($0,1,1) == "+") { print substr($0,2); next }
      if (substr($0,1,1) == "\\") next             # "\ No newline at end of file"
    }
  ' "$patch" > "$out/$f"
  if [[ ! -s "$out/$f" ]]; then
    echo "failed to extract $f from patch" >&2
    exit 1
  fi
done

echo "extracted ${#files[@]} files into $out/"
