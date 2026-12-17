#!/bin/sh
# One over-the-air update cycle on the Ibex demo system (model demo-pmp: PMP, reset controller), Verilator:
# version 1 of apps/ota-update boots (PMP locked), receives version 2 over the simulated UART, stages it and
# resets; the boot agent checks the staged update and installs it (or rejects it), then boots.
# usage: [V1_SVN=1] [UPDATE_SVN=2] [OTA_ATTACK=1] run_ota.sh [tamper] [max cycles]
#        tamper: OTA_TAMPER of the update (default none); V1_SVN: version the device runs; UPDATE_SVN: the update's
#        OTA_ATTACK=1: the running app is compromised and lowers the version in its own manifest first
# Builds needed first (with the same versions):
#   scripts/build.sh ibex-demo-system ota-update PMP_LOCK=1 [OTA_SVN=<V1_SVN>] [OTA_ATTACK=1]
#   scripts/build.sh ibex-demo-system ota-update PMP_LOCK=1 OTA_SVN=<UPDATE_SVN> [OTA_TAMPER=<tamper>]
# log: $OUT/run/ota-cycle_v<V1_SVN>-to-v<UPDATE_SVN>_<tamper>[_attack].log
. "$(dirname "$0")/env.sh"
T=${1:-none}; MAX=${2:-600000000}; V1_SVN=${V1_SVN:-1}; UPDATE_SVN=${UPDATE_SVN:-2}
case "${DILITHIUM_MODE:-2}" in 2) M=-mldsa44;; 3) M=-mldsa65;; 5) M=-mldsa87;; esac
[ "${MLDSA_VERIFY:-ref}" = lowmem ] && M=$M-lowmem
sfx() { [ "$1" = 1 ] || echo "-svn$1"; }
A=; [ "${OTA_ATTACK:-0}" = 1 ] && A=-attack
V1=$OUT/ibex-demo-system-pmplock$M$(sfx "$V1_SVN")$A/ota-update
V2=$OUT/ibex-demo-system-pmplock$M$(sfx "$UPDATE_SVN")$( [ "$T" = none ] || echo "-tamper-$T" )/ota-update
[ -f "$V1/app.elf" ] || { echo "no $V1/app.elf (see header)"; exit 1; }
[ -f "$V2/package.bin" ] || { echo "no update in $V2 (see header)"; exit 1; }
N=demo-pmp_ota-update_pmplock$(echo "$M$(sfx "$V1_SVN")$A" | tr '-' '_')
D=$OUT/run/$N
mkdir -p "$D"
: > "$D/sim_stdout.log"
: > "$D/ibex_demo_system.log"
PMP_LOCK=1 OTA_SVN=$V1_SVN "$ROOT/scripts/run_sim.sh" ota-update demo-pmp "$MAX" > /dev/null &
SIM=$!
python3 "$ROOT/tools/ota-send/send_update.py" "$D" "$V2/package.bin" "$V2/image.bin"
wait $SIM
L=$OUT/run/ota-cycle_v${V1_SVN}-to-v${UPDATE_SVN}_$T${A:+_attack}.log
cp "$OUT/run/$N.log" "$L"
cat "$L"
