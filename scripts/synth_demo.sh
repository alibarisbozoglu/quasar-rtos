#!/bin/sh
# Whole Ibex demo system (patched: 256 KiB RAM, reset controller), out-of-context Vivado synthesis + place & route.
# Same flow as scripts/synth_ibex.sh, but with the 20 ns clock the system runs at (5 ns is far out of reach for the
# whole system); only the number of PMP regions changes between runs.
# usage: synth_demo.sh <regions> [part] [period_ns]      regions: 0 (no PMP), 4, 8, 12 or 16
#        HIER=1 synth_demo.sh ...     keeps the module boundaries, for a breakdown per module (suffix -hier)
#        RAM_KB=128 synth_demo.sh ... another RAM size; SUFFIX=-k160t appends to the output directory name
# Output: $OUT/synth/demo-soc-pmp<regions>[<SUFFIX>][-hier]/, same files as synth_ibex.sh
set -e
. "$(dirname "$0")/env.sh"
N=${1:?usage: $0 <regions> [part] [period_ns]}; PART=${2:-xc7a100tftg256-2}; PERIOD=${3:-20.0}
W=$OUT/synth/fusesoc-demo
if [ ! -d "$W" ]; then
  S=$("$ROOT/scripts/demo_src.sh")
  mkdir -p "$OUT/synth"
  (cd "$S" && PATH=$OUT/venv_demo/bin:$PATH fusesoc --cores-root=. run --target=synth_cw305 --setup \
     --build-root="$W" lowrisc:ibex:demo_system > "$W.log" 2>&1)
fi
SV=$("$ROOT/scripts/demo_src.sh" "$N")/rtl/system/ibex_demo_system.sv
FLAT=rebuilt; O=$OUT/synth/demo-soc-pmp$N$SUFFIX
[ "${HIER:-0}" = 1 ] && { FLAT=none; O=$O-hier; }
mkdir -p "$O" && cd "$O"
vivado -mode batch -nojournal -log vivado.log -source "$ROOT/synth/ibex_ooc.tcl" \
  -tclargs "$W/synth_cw305-vivado" "$O" "PRIM_DEFAULT_IMPL=prim_pkg::ImplXilinx" "$PART" "$PERIOD" \
  ibex_demo_system $FLAT "$SV" > vivado_stdout.log 2>&1
grep RESULT vivado.log
