#!/bin/sh
# Build a Zephyr app for the Ibex demo system.
# usage: build_zephyr.sh [app] [cmake args]      app: zephyr/apps/<app>, default hello
# Needs a Zephyr checkout (scripts/setup_zephyr.sh). Zephyr is used unchanged; the SoC, board and UART driver
# come from this repository (zephyr/module.yml).
# Output: $OUT/zephyr-ibex-demo-system/<app>[-$VARIANT]/zephyr/zephyr.elf; run it with
#         scripts/run_sim.sh zephyr-<app>[-$VARIANT] demo      VARIANT (any name) keeps builds with other cmake args apart
set -e
. "$(dirname "$0")/env.sh"
A=${1:-hello}; [ $# -gt 0 ] && shift
[ -f "$ROOT/zephyr/apps/$A/CMakeLists.txt" ] || { echo "no app zephyr/apps/$A"; exit 1; }
[ -d "$ZEPHYR_WS/zephyr" ] || { echo "no Zephyr in $ZEPHYR_WS (scripts/setup_zephyr.sh)"; exit 1; }
B=$OUT/zephyr-ibex-demo-system/$A${VARIANT:+-$VARIANT}
export ZEPHYR_BASE="$ZEPHYR_WS/zephyr" ZEPHYR_TOOLCHAIN_VARIANT=cross-compile CROSS_COMPILE="$RV32"
PATH=$PATH:$ZEPHYR_WS/tools/usr/bin      # gperf, needed for user mode (scripts/setup_zephyr.sh)
cmake -GNinja -S "$ROOT/zephyr/apps/$A" -B "$B" -DBOARD=ibex_demo_system -DZEPHYR_MODULES="$ROOT" \
  -DPython3_EXECUTABLE="$ZEPHYR_WS/venv/bin/python3" "$@"
ninja -C "$B" -j6
