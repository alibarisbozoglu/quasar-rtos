#!/bin/sh
# Build a Zephyr app that starts behind the update agent (PMP locked), for a patched demo system (demo-pmp, demo-pmp8, ...).
# usage: build_zephyr_agent.sh <app> [cmake args]      DILITHIUM_MODE=2|3 (ML-DSA-44, default, or 65) selects the agent's verify
# Steps: scripts/build_zephyr.sh with CONFIG_QUASAR_BOOT_AGENT; the agent's sources (mk/boot-agent.mk: the same files, reference
# verify) linked with the finished image by zephyr/link-agent.ld; tools/ota-sign signs the image.
# Output: $OUT/zephyr-ibex-demo-system/<app>-$VARIANT/zephyr/zephyr.elf, replaced by the combined program; run it like any
#         Zephyr app (scripts/run_sim.sh zephyr-<app>-$VARIANT demo-pmp8). VARIANT defaults to agent.
set -e
. "$(dirname "$0")/env.sh"
A=${1:?usage: $0 <app> [cmake args]}; shift
export VARIANT=${VARIANT:-agent}; M=${DILITHIUM_MODE:-2}
B=$OUT/zephyr-ibex-demo-system/$A-$VARIANT; G=$B/agent
rm -rf "$B"      # zephyr.elf is replaced below, so always start again
"$ROOT/scripts/build_zephyr.sh" "$A" -DCONFIG_QUASAR_BOOT_AGENT=y -DEXTRA_DTC_OVERLAY_FILE="$ROOT/zephyr/agent.overlay" "$@"
mkdir -p "$G"
REF=$ROOT/third_party/dilithium/ref
CF="-march=rv32imc_zicsr_zifencei -mabi=ilp32 -mcmodel=medany -O2 -g -Wall -Wextra -ffunction-sections -fdata-sections
 -ffile-prefix-map=$ROOT/= -fno-tree-loop-distribute-patterns -DDILITHIUM_MODE=$M -DAGENT_MLDSA_REF=1 -DPLATFORM_PMP_LOCK=1
 -I$REF -I$ROOT/lib/ota -I$ROOT/lib/boot-agent"
O=
for s in lib/boot-agent/agent_start.S lib/boot-agent/agent.c lib/boot-agent/agent_regions.c lib/boot-agent/agent_mldsa_ref.c \
         platforms/ibex-demo-system/agent_console.c $(for f in fips202 ntt poly reduce rounding symmetric-shake; do
           echo third_party/dilithium/ref/$f.c; done); do
  o=$G/$(echo "$s" | tr / _).o; O="$O $o"
  "${RV32}gcc" $CF -c -o "$o" "$ROOT/$s"
done
cp "$B/zephyr/zephyr.elf" "$B/zephyr/zephyr-only.elf"
cp "$B/zephyr/zephyr.bin" "$G/image.bin"
echo '.section .zephyr_image, "a"; .incbin "image.bin"' > "$G/image.S"
(cd "$G" && "${RV32}gcc" $CF -c -o image.o image.S)
"${RV32}gcc" $CF -nostdlib -Wl,--gc-sections -Wl,--no-warn-rwx-segments -T "$ROOT/zephyr/link-agent.ld" -o "$G/app.elf" $O "$G/image.o" -lgcc
make -s -C "$ROOT/tools/ota-sign" DILITHIUM_MODE="$M" OUT="$OUT/host/ota-sign"
"$OUT/host/ota-sign/ota_sign$M" "$G/image.bin" 0x100000 1 1 "${OTA_TAMPER:-none}" "$G/package.bin" "$G/anchor.bin"
"${RV32}objcopy" --update-section .package="$G/package.bin" --update-section .anchor="$G/anchor.bin" "$G/app.elf"
cp "$G/app.elf" "$B/zephyr/zephyr.elf"
"${RV32}size" -A "$B/zephyr/zephyr.elf" | awk '$3 >= 1048576'
