#!/bin/sh
# Build the Ibex Simple System Verilator model (stock Ibex, unchanged).
# usage: build_sim.sh [small|maxperf] [jobs]       config: entry of third_party/ibex/ibex_configs.yaml
# Output: $OUT/sim/ibex-<config>/.../Vibex_simple_system
set -e
. "$(dirname "$0")/env.sh"
CFG=${1:-small}; J=${2:-6}
B=$OUT/sim/ibex-$CFG
mkdir -p "$OUT"; touch "$OUT/FUSESOC_IGNORE"
cd "$IBEX"
fusesoc --cores-root=. run --target=sim --tool=verilator --setup --build-root=$B \
  lowrisc:ibex:ibex_simple_system $(util/ibex_config.py $CFG fusesoc_opts)
W=$(dirname $(ls $B/*/sim-verilator/Makefile))
# newer Verilator versions make UNOPTFLAT fatal on Ibex (same as horcrux-ibex, ibex-pqc/tests)
grep -q Wno-UNOPTFLAT $W/config.mk || echo 'VERILATOR_OPTIONS += -Wno-UNOPTFLAT' >> $W/config.mk
make -C $W -j$J
echo "built $W/Vibex_simple_system"
