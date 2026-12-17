#!/bin/sh
# Ibex core alone, out-of-context Vivado synthesis + place & route (synth/ibex_ooc.tcl).
# usage: synth_ibex.sh <config> [part] [period_ns]   config: entry of third_party/ibex/ibex_configs.yaml
#        SET="PMPNumRegions=4" synth_ibex.sh maxperf-pmp     overrides parameters of the configuration;
#        the output directory then gets the suffix -PMPNumRegions4
#        HIER=1 synth_ibex.sh ...     keeps the module boundaries, for a breakdown per module (suffix -hier);
#                                     totals and Fmax are then slightly worse than without it
#        NAME=demo-pmp4-k160t synth_ibex.sh ...   names the output directory
# Output: $OUT/synth/<config>[-<overrides>]/ (util_route.rpt, util_hier_route.rpt, timing_route.rpt, path_route.rpt,
#         power_route.rpt, vivado.log); the last line of vivado.log is "RESULT wns <ns> fmax <MHz>".
set -e
. "$(dirname "$0")/env.sh"
CFG=${1:?usage: $0 <config> [part] [period_ns]}; PART=${2:-xc7a100tftg256-2}; PERIOD=${3:-5.0}
W=$OUT/synth/fusesoc
# the source list is the same for every configuration: set it up once
if [ ! -d "$W" ]; then
  (cd "$IBEX" && fusesoc --cores-root=. run --target=default --tool=vivado --setup --build-root="$W" \
     --mapping lowrisc:prim_xilinx:all:0.1 lowrisc:ibex:ibex_top > "$W.log" 2>&1)
fi
WORK=$(dirname "$(ls "$W"/*/default-vivado/*_0.1.tcl | head -1)")
# --Param=value (ibex_config.py) -> IBEX_Param=value
DEFS=$(cd "$IBEX" && util/ibex_config.py "$CFG" fusesoc_opts | tr ' ' '\n' | sed -n 's/^--\(.*\)/IBEX_\1/p' | tr '\n' ' ')
SUF=
for kv in $SET; do
  k=${kv%%=*}; v=${kv#*=}
  DEFS=$(echo "$DEFS" | sed "s/IBEX_$k=[^ ]*/IBEX_$k=$v/")
  SUF="$SUF-$k$v"
done
FLAT=rebuilt
[ "${HIER:-0}" = 1 ] && { FLAT=none; SUF=$SUF-hier; }
O=$OUT/synth/${NAME:-$CFG$SUF}
mkdir -p "$O" && cd "$O"
vivado -mode batch -nojournal -log vivado.log -source "$ROOT/synth/ibex_ooc.tcl" \
  -tclargs "$WORK" "$O" "$DEFS" "$PART" "$PERIOD" ibex_ooc_top $FLAT > vivado_stdout.log 2>&1
grep RESULT vivado.log
