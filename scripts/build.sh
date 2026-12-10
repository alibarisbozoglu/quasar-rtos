#!/bin/sh
# Build an app for a platform.
# usage: build.sh <platform> <app> [make args]      e.g. build.sh ibex-simple-system hello
#        build.sh ibex-simple-system isolation PMP_LOCK=1      (boot stage locks PMP; see platform.mk)
# Output: $OUT/<platform>[-variant]/<app>/app.elf
set -e
. "$(dirname "$0")/env.sh"
[ $# -ge 2 ] || { echo "usage: $0 <platform> <app> [make args]"; exit 1; }
P=$1; A=$2; shift 2
[ -d "$ROOT/platforms/$P" ] || { echo "no platform $P"; exit 1; }
[ -d "$ROOT/apps/$A" ] || { echo "no app $A"; exit 1; }
make -s -f "$ROOT/mk/app.mk" PLATFORM="$P" APP="$A" OUT="$OUT" FREERTOS="$FREERTOS" RV32="$RV32" -j6 "$@"
echo "built ($*)"
