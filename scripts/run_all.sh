#!/bin/sh
# Rebuild (from scratch, make -B) and rerun everything whose log is kept in results/logs/, then copy the logs
# there.
# usage: run_all.sh [jobs]          (Verilator models needed: small, maxperf, maxperf-pmp, demo, demo-pmp;
#                                    scripts/build_sim.sh <model>). Takes about 15 min with 5 jobs.
. "$(dirname "$0")/env.sh"
J=${1:-5}
cd "$ROOT" || exit 1
# one run per line: variables | platform | app | model   (variables apply to the build and the run)
RUNS="
 | ibex-simple-system | hello | small
 | ibex-simple-system | hello | maxperf
 | ibex-simple-system | hello | maxperf-pmp
PMP_LOCK=1 | ibex-simple-system | hello | maxperf-pmp
PMP_LOCK=1 DILITHIUM_MODE=2 | ibex-simple-system | hello | maxperf-pmp
PMP_LOCK=1 DILITHIUM_MODE=5 | ibex-simple-system | hello | maxperf-pmp
PMP_LOCK=1 OTA_TAMPER=image | ibex-simple-system | hello | maxperf-pmp
PMP_LOCK=1 OTA_TAMPER=signature | ibex-simple-system | hello | maxperf-pmp
PMP_LOCK=1 OTA_TAMPER=manifest | ibex-simple-system | hello | maxperf-pmp
PMP_LOCK=1 OTA_TAMPER=key | ibex-simple-system | hello | maxperf-pmp
PMP_LOCK=1 OTA_TAMPER=rollback | ibex-simple-system | hello | maxperf-pmp
 | ibex-simple-system | isolation | small
 | ibex-simple-system | isolation | maxperf-pmp
PMP_LOCK=1 | ibex-simple-system | isolation | maxperf-pmp
 | ibex-simple-system | mldsa-verify | small
PMP_LOCK=1 | ibex-simple-system | mldsa-verify | maxperf-pmp
 | ibex-demo-system | hello | demo
PMP_LOCK=1 | ibex-demo-system | hello | demo-pmp
PMP_LOCK=1 | ibex-demo-system | isolation | demo-pmp
PMP_LOCK=1 MLDSA_VERIFY=ref | ibex-demo-system | hello | demo-pmp
PMP_LOCK=1 MLDSA_VERIFY=ref DILITHIUM_MODE=2 | ibex-demo-system | hello | demo-pmp
PMP_LOCK=1 MLDSA_VERIFY=ref DILITHIUM_MODE=5 | ibex-demo-system | hello | demo-pmp
MLDSA_VERIFY=ref | ibex-demo-system | isolation | demo-pmp
PMP_LOCK=1 MLDSA_VERIFY=ref | ibex-demo-system | isolation | demo-pmp
PMP_LOCK=1 MLDSA_VERIFY=ref OTA_TAMPER=image | ibex-demo-system | hello | demo-pmp
PMP_LOCK=1 MLDSA_VERIFY=ref OTA_TAMPER=signature | ibex-demo-system | hello | demo-pmp
PMP_LOCK=1 MLDSA_VERIFY=ref OTA_TAMPER=manifest | ibex-demo-system | hello | demo-pmp
PMP_LOCK=1 MLDSA_VERIFY=ref OTA_TAMPER=key | ibex-demo-system | hello | demo-pmp
PMP_LOCK=1 MLDSA_VERIFY=ref OTA_TAMPER=rollback | ibex-demo-system | hello | demo-pmp
"
mkdir -p "$OUT/run"; touch "$OUT/run/.run_all_start"     # only logs written after this are collected
echo "$RUNS" | while IFS='|' read -r vars plat app model; do
  [ -n "$plat" ] || continue
  env $vars scripts/build.sh $plat $app $vars -B > /dev/null || echo "BUILD FAILED: $vars $plat $app"
done
echo "$RUNS" | grep '|' | xargs -P "$J" -I{} sh -c '
  vars=$(echo "{}" | cut -d"|" -f1); app=$(echo "{}" | cut -d"|" -f3 | tr -d " "); model=$(echo "{}" | cut -d"|" -f4 | tr -d " ")
  env $vars scripts/run_sim.sh $app $model > /dev/null 2>&1'
# the update cycles (sequential: they share the UART run directory)
for b in "OTA_SVN=1" "OTA_SVN=2" "OTA_SVN=3" "OTA_SVN=3 OTA_ATTACK=1" "OTA_SVN=2 OTA_TAMPER=signature" "OTA_SVN=2 OTA_TAMPER=image"; do
  scripts/build.sh ibex-demo-system ota-update PMP_LOCK=1 $b -B > /dev/null || echo "BUILD FAILED: ota-update $b"
done
scripts/run_ota.sh none > /dev/null; scripts/run_ota.sh signature > /dev/null; scripts/run_ota.sh image > /dev/null
V1_SVN=3 UPDATE_SVN=2 scripts/run_ota.sh none > /dev/null
# a compromised v3 app lowers its own version first: v2 must still be refused
OTA_ATTACK=1 V1_SVN=3 UPDATE_SVN=2 scripts/run_ota.sh none > /dev/null
mkdir -p results/logs
find "$OUT/run" -maxdepth 1 -name '*.log' -newer "$OUT/run/.run_all_start" | while read -r f; do
  case "$(basename "$f")" in demo-pmp_ota-update*) continue;; esac     # kept as ota-cycle_*.log
  cp "$f" results/logs/
done
grep -q "staged update REJECT security version" results/logs/ota-cycle_v3-to-v2_none_attack.log ||
  echo "ROLLBACK ATTACK NOT REFUSED: results/logs/ota-cycle_v3-to-v2_none_attack.log"
grep -L "result PASS\|agent REJECT\|result REJECTED" results/logs/*.log | sed 's/^/no PASS or REJECT line (expected only for zephyr-usermode_default-align): /'
grep -l "result FAIL" results/logs/*.log | sed 's/^/FAIL (expected only for the unprotected isolation runs and zephyr-usermode_default-align_noguard): /'

python3 "$ROOT/scripts/collect_results.py"
