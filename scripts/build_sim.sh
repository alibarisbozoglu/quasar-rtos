#!/bin/sh
# Build a Verilator model (stock RTL, unchanged).
# usage: build_sim.sh [small|maxperf|maxperf-pmp|...] [jobs]   Ibex Simple System, config from
#                                                             third_party/ibex/ibex_configs.yaml
#        build_sim.sh demo [jobs]                             Ibex demo system (third_party/ibex-demo-system)
#        build_sim.sh demo-pmp [jobs]                         the demo system with hw/ibex-demo-system/*.patch
#                                                             (PMP with 4 regions, software core reset), applied
#                                                             to a copy (scripts/demo_src.sh)
#        build_sim.sh demo-pmp8 [jobs]                        the same with 8 PMP regions (also 12, 16)
# Output: $OUT/sim/ibex-<config>/.../Vibex_simple_system, or $OUT/sim/<demo|demo-pmp>/sim-verilator/Vtop_verilator
set -e
. "$(dirname "$0")/env.sh"
CFG=${1:-small}; J=${2:-6}
B=$OUT/sim/ibex-$CFG
mkdir -p "$OUT"; touch "$OUT/FUSESOC_IGNORE"

case $CFG in demo|demo-pmp*)
  # The demo system's generators need lowRISC's FuseSoC fork: a private venv, the system FuseSoC is untouched
  V=$OUT/venv_demo
  [ -x "$V/bin/fusesoc" ] || { python3 -m venv "$V" && "$V/bin/pip" install -q -r "$DEMO/python-requirements.txt"; }
  SRC=$DEMO
  if [ "$CFG" != demo ]; then
    N=${CFG#demo-pmp}; SRC=$("$ROOT/scripts/demo_src.sh" "${N:-4}")
  fi
  B=$OUT/sim/$CFG
  cd "$SRC"
  PATH=$V/bin:$PATH fusesoc --cores-root=. run --target=sim --tool=verilator --setup --build-root="$B" \
    lowrisc:ibex:demo_system
  W=$B/sim-verilator
  grep -q Wno-UNOPTFLAT "$W/config.mk" || echo 'VERILATOR_OPTIONS += -Wno-UNOPTFLAT' >> "$W/config.mk"
  make -C "$W" -j"$J"
  echo "built $W/Vtop_verilator"
  exit 0;;
esac
cd "$IBEX"
fusesoc --cores-root=. run --target=sim --tool=verilator --setup --build-root=$B \
  lowrisc:ibex:ibex_simple_system $(util/ibex_config.py $CFG fusesoc_opts)
W=$(dirname $(ls $B/*/sim-verilator/Makefile))
# newer Verilator versions make UNOPTFLAT fatal on Ibex (same as horcrux-ibex, ibex-pqc/tests)
grep -q Wno-UNOPTFLAT $W/config.mk || echo 'VERILATOR_OPTIONS += -Wno-UNOPTFLAT' >> $W/config.mk
make -C $W -j$J
echo "built $W/Vibex_simple_system"
