#!/bin/sh
# Patched demo system sources (hw/ibex-demo-system/*.patch, applied to a copy; the submodule is not changed).
# usage: demo_src.sh [regions]      PMP regions: 4 (default, as in the patch), 8, 12, 16, or 0 for no PMP
# Prints the directory: $OUT/src/ibex-demo-system-pmp-<patch checksum>[-r<regions>]. A changed patch gets a new copy.
set -e
. "$(dirname "$0")/env.sh"
N=${1:-4}
SUM=$(cat "$ROOT"/hw/ibex-demo-system/*.patch | sha256sum | cut -c1-12)
SRC=$OUT/src/ibex-demo-system-pmp-$SUM
[ "$N" = 4 ] || SRC=$SRC-r$N
if [ ! -d "$SRC" ]; then
  mkdir -p "$SRC.tmp"; touch "$OUT/FUSESOC_IGNORE"
  git -C "$DEMO" archive HEAD | tar -x -C "$SRC.tmp"
  for p in "$ROOT"/hw/ibex-demo-system/*.patch; do patch -s -d "$SRC.tmp" -p1 < "$p" >&2; done
  F=$SRC.tmp/rtl/system/ibex_demo_system.sv
  if [ "$N" = 0 ]; then sed -i "s/\(\.PMPEnable *( *\)1'b1/\11'b0/" "$F"
  else sed -i "s/\(\.PMPNumRegions *( *\)4 /\1$N /" "$F"; fi
  mv "$SRC.tmp" "$SRC"
fi
echo "$SRC"
