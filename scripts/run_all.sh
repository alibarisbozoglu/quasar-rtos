#!/bin/sh
# Rebuild (from scratch, make -B) and rerun everything whose log is kept in results/logs/, then copy the logs
# there.
# usage: run_all.sh [jobs]          (Verilator models needed: small, maxperf, maxperf-pmp, demo, demo-pmp, and for
#                                    Zephyr demo-pmp8, demo-pmp12, demo-pmp16; scripts/build_sim.sh <model>).
# The Zephyr runs need scripts/setup_zephyr.sh and are skipped, with a message, without it. Takes about 35 min with 5 jobs.
. "$(dirname "$0")/env.sh"
J=${1:-5}
cd "$ROOT" || exit 1
# one run per line: variables | platform | app | model   (variables apply to the build and the run)
RUNS="
 | ibex-simple-system | hello | small
 | ibex-simple-system | hello | maxperf
 | ibex-simple-system | hello | maxperf-pmp
PMP_LOCK=1 | ibex-simple-system | hello | maxperf-pmp
PMP_LOCK=1 DILITHIUM_MODE=3 | ibex-simple-system | hello | maxperf-pmp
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
MLDSA_VERIFY=lowmem | ibex-demo-system | hello | demo
PMP_LOCK=1 | ibex-demo-system | hello | demo-pmp
PMP_LOCK=1 DILITHIUM_MODE=3 | ibex-demo-system | hello | demo-pmp
PMP_LOCK=1 DILITHIUM_MODE=5 | ibex-demo-system | hello | demo-pmp
 | ibex-demo-system | isolation | demo-pmp
PMP_LOCK=1 | ibex-demo-system | isolation | demo-pmp
PMP_LOCK=1 OTA_TAMPER=image | ibex-demo-system | hello | demo-pmp
PMP_LOCK=1 OTA_TAMPER=signature | ibex-demo-system | hello | demo-pmp
PMP_LOCK=1 OTA_TAMPER=manifest | ibex-demo-system | hello | demo-pmp
PMP_LOCK=1 OTA_TAMPER=key | ibex-demo-system | hello | demo-pmp
PMP_LOCK=1 OTA_TAMPER=rollback | ibex-demo-system | hello | demo-pmp
PMP_LOCK=1 | ibex-demo-system | mldsa-verify | demo-pmp
PMP_LOCK=1 DILITHIUM_MODE=3 | ibex-demo-system | mldsa-verify | demo-pmp
PMP_LOCK=1 DILITHIUM_MODE=5 MLDSA_VERIFY=lowmem | ibex-demo-system | mldsa-verify | demo-pmp
"
# Every run uses the reference ML-DSA verify and ML-DSA-44 unless it says otherwise. Two runs have MLDSA_VERIFY=lowmem, only for
# the update agent's check at boot: the stock demo system (128 KiB RAM; it tests FreeRTOS, not ML-DSA), and ML-DSA-87 in a
# FreeRTOS task (two reference verifies of ML-DSA-87 do not fit into 256 KiB).
# Zephyr: log name | app | model | build variant | cmake args
GUARD=-DCONFIG_HW_STACK_PROTECTION=y
P2=-DCONFIG_PMP_POWER_OF_TWO_ALIGNMENT=y
USER=-DEXTRA_CONF_FILE=user.conf
ZRUNS="
demo_zephyr-hello | hello | demo | |
demo-pmp16_zephyr-usermode | usermode | demo-pmp16 | 16 | -DCONFIG_PMP_SLOTS=16 $GUARD
demo-pmp8_zephyr-usermode | usermode | demo-pmp8 | 8 | -DCONFIG_PMP_SLOTS=8 $GUARD
demo-pmp_zephyr-usermode_default-align | usermode | demo-pmp | 4-guard | -DCONFIG_PMP_SLOTS=4 $GUARD
demo-pmp_zephyr-usermode_default-align_noguard | usermode | demo-pmp | 4 | -DCONFIG_PMP_SLOTS=4
demo-pmp_zephyr-usermode_pow2 | usermode | demo-pmp | 4-pow2 | -DCONFIG_PMP_SLOTS=4 $P2
$(for p in 44:2 65:3 87:5; do a=${p%:*}; m="-DDILITHIUM_MODE=${p#*:}"; z=zephyr-mldsa-verify-$a
  echo "demo-pmp_$z | mldsa-verify | demo-pmp | $a | $m"
  echo "demo-pmp8_$z-user | mldsa-verify | demo-pmp8 | $a-user | $m $USER"
done)
demo-pmp8_zephyr-usermode-agent | usermode | demo-pmp8 | 8-agent | AGENT -DCONFIG_PMP_SLOTS=8 $P2
demo-pmp_zephyr-mldsa-verify-44-agent | mldsa-verify | demo-pmp | 44-agent | AGENT
demo-pmp12_zephyr-mldsa-verify-44-agent-user | mldsa-verify | demo-pmp12 | 44-agent-user | AGENT -DCONFIG_PMP_SLOTS=12 $USER
"
# AGENT: Zephyr behind the locked update agent (scripts/build_zephyr_agent.sh)
mkdir -p "$OUT/run"; touch "$OUT/run/.run_all_start"     # only logs written after this are collected
echo "$RUNS" | while IFS='|' read -r vars plat app model; do
  [ -n "$plat" ] || continue
  env $vars scripts/build.sh $plat $app $vars -B > /dev/null || echo "BUILD FAILED: $vars $plat $app"
done
echo "$RUNS" | grep '|' | xargs -P "$J" -I{} sh -c '
  vars=$(echo "{}" | cut -d"|" -f1); app=$(echo "{}" | cut -d"|" -f3 | tr -d " "); model=$(echo "{}" | cut -d"|" -f4 | tr -d " ")
  env $vars scripts/run_sim.sh $app $model > /dev/null 2>&1'
# Zephyr
if [ -d "$ZEPHYR_WS/zephyr" ]; then
  echo "$ZRUNS" | while IFS='|' read -r log app model var args; do
    [ -n "$app" ] || continue
    app=$(echo $app) var=$(echo $var)
    rm -rf "$OUT/zephyr-ibex-demo-system/$app${var:+-$var}"
    b=build_zephyr.sh; case $args in *AGENT*) b=build_zephyr_agent.sh; args=${args#*AGENT};; esac
    VARIANT=$var scripts/$b $app $args > /dev/null 2>&1 < /dev/null || echo "BUILD FAILED: zephyr $app $var"
  done
  echo "$ZRUNS" | grep '|' | xargs -P "$J" -I{} sh -c '
    f() { echo "{}" | cut -d"|" -f"$1" | tr -d " "; }
    app=zephyr-$(f 2); [ -n "$(f 4)" ] && app=$app-$(f 4)
    scripts/run_sim.sh "$app" "$(f 3)" 300000000 > /dev/null 2>&1
    [ "$(f 3)_$app" = "$(f 1)" ] || mv "$0/run/$(f 3)_$app.log" "$0/run/$(f 1).log"' "$OUT"
else
  echo "Zephyr runs skipped: no Zephyr in $ZEPHYR_WS (scripts/setup_zephyr.sh); their logs are not updated"
fi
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
grep -L "result PASS\|result FAIL\|agent REJECT\|result REJECTED" results/logs/*.log | sed 's/^/no PASS or REJECT line (expected only for zephyr-usermode_default-align): /'
grep -l "result FAIL" results/logs/*.log | sed 's/^/FAIL (expected only for the unprotected isolation runs and zephyr-usermode_default-align_noguard): /'

python3 "$ROOT/scripts/collect_results.py"
