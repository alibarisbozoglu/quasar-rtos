# Plan: RTOS on the QUASAR low-end cores

Goal (T1.5, ITU part of the low-end / high-end split): on the low-end candidates Ibex, HORNET and TinyRocket,
1. Zephyr and FreeRTOS ports,
2. OTA updates,
3. user mode and embedded TLS tests with Zephyr,
4. feasibility of side-channel analysis.

## Structure (agreed 2026-12-08)

- One repo, `~/gstl/quasar-rtos`.
- Core and board code goes in `platforms/`, test programs in `apps/`, shared by all platforms.
- Upstream code goes in `third_party/` as pinned submodules and is used unchanged.
- Large builds (Zephyr, Chipyard) go to /mnt/depo via `OUT=`.
- Do not push anything. Commit only when asked.

## 1. FreeRTOS on Ibex, Verilator (2026-12-08): done

- FreeRTOS-Kernel V11.3.3 and Ibex c06c5bde as submodules.
- `platforms/ibex-simple-system`:
  - the stock RISC-V port with the Simple System timer (mtime 0x30000, mtimecmp 0x30008);
  - a vector table that jumps to the port's vectored entry points;
  - a chip extensions header (mtime present, no CLINT, no extra registers);
  - a linker script, console and exit through SIM_CTRL, and FreeRTOS hooks.
- `apps/hello`: tick, queue, timer, preempt, slice and mutex checks, plus the notification round-trip
  cycles.
- Results: PASS on Ibex small and maxperf. Round trip is 1,088 cycles (small) and 784 cycles (maxperf), 636
  instructions. Each run takes about 12 s.

## 2. Locked PMP on Ibex maxperf-pmp (2026-12-10): done

- Question: can FreeRTOS, unchanged and in M-mode, meet T1.2 AUTH-04 with the update agent in a boot stage
  behind locked PMP? Per-task U-mode isolation is not required by any WP1 document.
- Boot stage `agent.c`: agent stand-in (secret checked against a trust anchor), then with `PMP_LOCK=1` two
  locked NAPOT entries: anchor read-only, agent region no access.
- `apps/isolation`: 8/8 checks pass. Read, write and call of the agent region fault from any task; clearing
  the PMP CSRs from M-mode is ignored. The same app without the lock reads the secret and runs the agent.
- `hello` passes behind the lock. Round trip is 784 cycles without the lock and 781 with it, so PMP costs no
  cycles.
- Open: ask T1.2 whether boot-time isolation is enough.
- Added (2026-12-10): edge tests (byte/halfword/word at both edges of each region, misaligned words across
  the edges) and a sweep of every word of both regions: 12/12 pass with the lock, all new checks fail
  without it. Finding: a misaligned store across a protected edge faults but writes its unprotected half.

## 3. PMP area and Fmax (2026-12-10): done

- `scripts/synth_ibex.sh`: Ibex core alone, out of context, xc7a100tftg256-2, 5 ns, post-route (T1.5 method).
- maxperf 3,552 LUT / 85.4 MHz. With PMP: 4 regions +1,419 LUT / 84.6 MHz, 8 regions +2,906 / 81.6 MHz,
  16 regions +5,702 / 74.7 MHz. About 355 LUT per region; from 8 regions up the PMP check is the critical path.
- Conclusion: the boot-time lock needs 2 entries, so use PMPNumRegions=4. Zephyr user mode would need more.

## 4. ML-DSA verify in the boot stage (started 2026-12-10)

Goal: replace the stand-in agent with a real update check, and measure T1.2 PERF-01 (peak RAM of the whole
update process < 50 kB) and PERF-02 (ML-DSA verify < 150 ms) on Ibex, inside the PMP-locked agent region.

Problem: the pq-crystals reference verify holds A, z, t1, w1 and h at once. For ML-DSA-65 (K=6, L=5) that is
about 55 KB of stack, above PERF-01 on its own and above the 32 KiB agent region.

Plan:
1. `third_party/dilithium`: pq-crystals/dilithium at d35ba3f (same commit as ibex-pqc), used unchanged.
2. `lib/mldsa-lowmem/mldsa_verify_lowmem.c`: the same verification, row by row. Per row i: expand A[i][j] one at a
   time and accumulate A[i]·ẑ; unpack t1[i] from the public key; subtract c·t1[i]·2^d; inverse NTT; apply
   the hints of row i; pack w1[i] and absorb it into SHAKE256. Live: ẑ (L polys), ĉ, two temporaries, one
   SHAKE state: about 10 KB for ML-DSA-65. Hints are validated in full first, exactly as unpack_sig does.
3. Host check (native gcc): the low-memory verify must agree with the reference crypto_sign_verify on
   valid signatures and on corrupted ones (signature, public key, message and context bit flips; malformed
   hints; z out of range). Modes 2, 3, 5.
4. Update package: a manifest (magic, security version, image size, SHAKE256-512 digest of the image),
   signed with ML-DSA-65 under a dedicated context string (AUTH-02, AUTH-03), plus the public key. A host
   tool signs the linked application image and writes the package into the ELF (`objcopy --update-section`).
   The trust anchor holds the hash of the public key (KEY-02).
5. Boot stage: on its own stack inside the agent region, hash the public key and compare with the anchor,
   hash the image and compare with the manifest, verify the signature; only then lock PMP and start
   FreeRTOS. A rejected package stops the boot (exit code).
   Done 2026-12-10: 1,000 key pairs per parameter set, about 27,000 cases each, 0 mismatches.

Design decisions (2026-12-10):
- Reset goes to the agent. The reset vector (in the signed image, one jump) is the only instruction that
  runs unverified; on a board the boot address would be the bootloader ROM. The agent runs on its own stack,
  verifies, wipes its stack, locks PMP, then jumps to the application's reset_handler.
- Three PMP entries (PMPNumRegions=4 is enough): anchor R; agent code R+X (immutable like a boot ROM; must
  stay executable because the lock is the agent's last instruction and Ibex checks the next fetch against
  the new configuration); agent data and stack --- (secret and verifier state).
- The agent is self-contained: built with -fno-tree-loop-distribute-patterns so the compiler adds no memset
  calls, and a link-time check fails the build if agent objects reference anything outside the agent.
- Package region (manifest, public key, signature) is not protected: it is verified data.
6. Measure on Ibex maxperf-pmp (4 regions) and small: cycles per step, peak agent stack, code size; a
   tampered image and a tampered signature must be rejected. Compare with the reference verify (cycles,
   stack).

Results (2026-12-10), all steps done:
- ML-DSA-65 on maxperf-pmp, PMP locked: key hash 0.35 M, image digest 3.26 M (18.8 KB image), verify 5.98 M,
  total 9.60 M cycles; agent stack peak 10,324 B; agent code 14.5 KB; package 5,352 B. small: verify 7.85 M.
  ML-DSA-44 3.56 M / 9.3 KB, ML-DSA-87 10.15 M / 12.4 KB.
- PERF-02: 120 ms at 50 MHz on maxperf (minimum clock 39.9 MHz); small needs 52.3 MHz.
- PERF-01: 15.7 KB (agent stack + package) for ML-DSA-65; the reference verify alone needs 58.5 KB.
- Reference against low-memory verify on Ibex: same cycles (6.00 M / 6.00 M), 58,492 B against 10,364 B.
- All five tamper modes rejected with the right reason; the application never starts.
- isolation: 15/15 with three regions (anchor R, agent code R X, agent data ---).
- Finding: image hashing (174 cycles/byte) will dominate boot time for realistic images; Keccak
  acceleration would matter more than a faster ML-DSA.
- Open: fault hardening (PHY-01), persistent counter, receive path (UART, demo system), A/B slots.


- FreeRTOS on HORNET: `platforms/hornet-soc`. HORNET has its own timer and memory map, and builds with its
  `sw/common.mk` flags.
- FreeRTOS on TinyRocket (Chipyard, HTIF console, CLINT): `platforms/tinyrocket`.
- `apps/rtos-bench`: interrupt latency, context switch with a yield, and a semaphore ping-pong, to compare
  the cores.
- Zephyr: a west workspace on /mnt/depo, then Ibex. Check which Ibex boards Zephyr has (OpenTitan
  Earl Grey uses Ibex). The Simple System will probably need its own board and SoC definition.
- The Ibex demo system on FPGA (`platforms/ibex-demo-system`): UART and timer, same apps.
