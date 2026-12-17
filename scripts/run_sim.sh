#!/bin/sh
# Run an app on a Verilator model.
# usage: run_sim.sh <app> [small|maxperf|maxperf-pmp|demo|demo-pmp] [max cycles]      (default: ML-DSA-44)
#          small, maxperf, ...: Ibex Simple System (build: scripts/build.sh ibex-simple-system <app>)
#          demo, demo-pmp:      Ibex demo system, stock or with hw/ibex-demo-system patches (PMP, reset)
#                               (build: scripts/build.sh ibex-demo-system <app>)
#          demo-pmp8, demo-pmp12, demo-pmp16: demo-pmp with more PMP entries (default 4)
#        PMP_LOCK=1 run_sim.sh <app> maxperf-pmp      runs the PMP_LOCK build of the app
#        PMP_LOCK, DILITHIUM_MODE, MLDSA_VERIFY, OTA_SVN, OTA_TAMPER and OTA_ATTACK select the build variant, as in
#        mk/boot-agent.mk
# log: $OUT/run/<ibex-config|demo>_<app>[_variant].log (program output, UART output on the demo system, and
#      the simulator's exit status, which is 0 also when a test fails); the end is printed
. "$(dirname "$0")/env.sh"
A=$1; CFG=${2:-small}; MAX=${3:-200000000}
case $CFG in demo|demo-pmp*)
  P=ibex-demo-system; N=$CFG; SLOG=ibex_demo_system.log
  SIM=$OUT/sim/$CFG/sim-verilator/Vtop_verilator
  [ -x "$SIM" ] || { echo "no simulator for $CFG (scripts/build_sim.sh $CFG)"; exit 1; };;
*)
  P=ibex-simple-system; N=ibex-$CFG; SLOG=ibex_simple_system.log
  SIM=$(ls "$OUT"/sim/ibex-"$CFG"/*/sim-verilator/Vibex_simple_system 2>/dev/null) ||
    { echo "no simulator for $CFG (scripts/build_sim.sh $CFG)"; exit 1; };;
esac
V=
[ "${PMP_LOCK:-0}" = 1 ] && V=-pmplock
case "${DILITHIUM_MODE:-2}" in 2) V=$V-mldsa44;; 3) V=$V-mldsa65;; 5) V=$V-mldsa87;; esac
[ "${MLDSA_VERIFY:-ref}" = lowmem ] && V=$V-lowmem
[ "${OTA_SVN:-1}" != 1 ] && V=$V-svn$OTA_SVN
[ "${OTA_TAMPER:-none}" != none ] && V=$V-tamper-$OTA_TAMPER
[ "${OTA_ATTACK:-0}" = 1 ] && V=$V-attack
S=$(echo "$V" | tr '-' '_')
ELF=$OUT/$P$V/$A/app.elf
case $A in zephyr-*) S=;; esac
# Zephyr apps: run_sim.sh zephyr-<app> demo (scripts/build_zephyr.sh <app>)
case $A in zephyr-*) ELF=$OUT/zephyr-$P/${A#zephyr-}/zephyr/zephyr.elf;; esac
[ -f "$ELF" ] || { echo "no $ELF (scripts/build.sh $P $A with the same variables)"; exit 1; }
D=$OUT/run/${N}_$A$S; L=$OUT/run/${N}_$A$S.log
mkdir -p "$D" && cd "$D" || exit 1
: > "$SLOG"
: > uart0.log
s=$(date +%s)
"$SIM" --meminit=ram,"$ELF" --term-after-cycles="$MAX" +ibex_tracer_enable=0 > sim_stdout.log 2>&1 < /dev/null
rc=$?
{
  cat "$SLOG"
  if [ -s uart0.log ]; then echo "--- uart0 ---"; tr -d '\r' < uart0.log; echo "--- end uart0 ---"; fi
  echo "simulator rc $rc after $(( $(date +%s) - s )) s"
} > "$L"
tail -n 40 "$L"
