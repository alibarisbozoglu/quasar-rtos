#!/bin/sh
# Build a Verilator model (stock RTL, unchanged).
# usage: build_sim.sh [small|maxperf|maxperf-pmp|...] [jobs]   Ibex Simple System, config from
#                                                             third_party/ibex/ibex_configs.yaml
#        build_sim.sh demo [jobs]                             Ibex demo system (third_party/ibex-demo-system)
#        build_sim.sh demo-pmp [jobs]                         the demo system with hw/ibex-demo-system/*.patch
#                                                             (PMP, software core reset), applied to a copy in
#                                                             $OUT/src/ibex-demo-system-pmp-<patch checksum>
#                                                             (the submodule is not changed; a changed patch
#                                                             gets a new copy)
# Output: $OUT/sim/ibex-<config>/.../Vibex_simple_system, or $OUT/sim/<demo|demo-pmp>/sim-verilator/Vtop_verilator
set -e
. "$(dirname "$0")/env.sh"
CFG=${1:-small}; J=${2:-6}
B=$OUT/sim/ibex-$CFG
mkdir -p "$OUT"; touch "$OUT/FUSESOC_IGNORE"

if [ "$CFG" = demo ] || [ "$CFG" = demo-pmp ]; then
  # The demo system's generators need lowRISC's FuseSoC fork: a private venv, the system FuseSoC is untouched
  V=$OUT/venv_demo
  [ -x "$V/bin/fusesoc" ] || { python3 -m venv "$V" && "$V/bin/pip" install -q -r "$DEMO/python-requirements.txt"; }
  SRC=$DEMO
  if [ "$CFG" = demo-pmp ]; then
    SUM=$(cat "$ROOT"/hw/ibex-demo-system/*.patch | sha256sum | cut -c1-12)
    SRC=$OUT/src/ibex-demo-system-pmp-$SUM
    if [ ! -d "$SRC" ]; then
      mkdir -p "$SRC"
      git -C "$DEMO" archive HEAD | tar -x -C "$SRC"
      for p in "$ROOT"/hw/ibex-demo-system/*.patch; do patch -d "$SRC" -p1 < "$p"; done
    fi
  fi
  B=$OUT/sim/$CFG
  cd "$SRC"
  PATH=$V/bin:$PATH fusesoc --cores-root=. run --target=sim --tool=verilator --setup --build-root="$B" \
    lowrisc:ibex:demo_system
  W=$B/sim-verilator
  grep -q Wno-UNOPTFLAT "$W/config.mk" || echo 'VERILATOR_OPTIONS += -Wno-UNOPTFLAT' >> "$W/config.mk"
  make -C "$W" -j"$J"
  echo "built $W/Vtop_verilator"
  exit 0
fi
cd "$IBEX"
fusesoc --cores-root=. run --target=sim --tool=verilator --setup --build-root=$B \
  lowrisc:ibex:ibex_simple_system $(util/ibex_config.py $CFG fusesoc_opts)
W=$(dirname $(ls $B/*/sim-verilator/Makefile))
# newer Verilator versions make UNOPTFLAT fatal on Ibex (same as horcrux-ibex, ibex-pqc/tests)
grep -q Wno-UNOPTFLAT $W/config.mk || echo 'VERILATOR_OPTIONS += -Wno-UNOPTFLAT' >> $W/config.mk
make -C $W -j$J
echo "built $W/Vibex_simple_system"
