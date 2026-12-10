#!/bin/sh
# Run an app on the Ibex Simple System Verilator model.
# usage: run_sim.sh <app> [small|maxperf|maxperf-pmp] [max cycles]
#        PMP_LOCK=1 run_sim.sh <app> maxperf-pmp      runs the PMP_LOCK build of the app
#        PMP_LOCK, DILITHIUM_MODE and OTA_TAMPER select the build variant, as in platform.mk
# log: $OUT/run/ibex-<config>_<app>[_pmplock].log (program output + simulator exit code); the end is printed
. "$(dirname "$0")/env.sh"
A=$1; CFG=${2:-small}; MAX=${3:-200000000}
SIM=$(ls "$OUT"/sim/ibex-"$CFG"/*/sim-verilator/Vibex_simple_system 2>/dev/null) ||
  { echo "no simulator for $CFG (scripts/build_sim.sh $CFG)"; exit 1; }
V=
[ "${PMP_LOCK:-0}" = 1 ] && V=-pmplock
case "${DILITHIUM_MODE:-3}" in 2) V=$V-mldsa44;; 5) V=$V-mldsa87;; esac
[ "${OTA_TAMPER:-none}" != none ] && V=$V-tamper-$OTA_TAMPER
S=$(echo "$V" | tr '-' '_')
ELF=$OUT/ibex-simple-system$V/$A/app.elf
[ -f "$ELF" ] || { echo "no $ELF (scripts/build.sh ibex-simple-system $A with the same variables)"; exit 1; }
D=$OUT/run/ibex-${CFG}_$A$S; L=$OUT/run/ibex-${CFG}_$A$S.log
mkdir -p "$D" && cd "$D" || exit 1
rm -f ibex_simple_system.log
s=$(date +%s)
"$SIM" --meminit=ram,"$ELF" --term-after-cycles="$MAX" +ibex_tracer_enable=0 > sim_stdout.log 2>&1 < /dev/null
rc=$?
{ cat ibex_simple_system.log; echo "simulator rc $rc after $(( $(date +%s) - s )) s"; } > "$L"
tail -n 40 "$L"
