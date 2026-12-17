# FreeRTOS and Zephyr on Ibex: area and ML-DSA verify

Measured 2026-12-16 and 2026-12-17 on the Ibex demo system. FreeRTOS V11.3.3, Zephyr v4.5.0.

## Summary

- **RAM: use the low-memory verify.** It takes the same cycles as the reference with about 10 KB of stack instead of
  58 KB (ML-DSA-65). With it, the verify, the RTOS and the package need 19-32 KB for every parameter set, within the
  50 KB of PERF-01. The exception is Zephyr user threads with only 4 regions: 52-56 KB, above the limit. The download
  buffer comes on top. With the reference, ML-DSA-65 and 87 miss the limit on both RTOSes.
- **Verify speed does not depend on the RTOS.** The cycle counts differ by less than 1 % for every ML-DSA parameter set.
- **Area does not depend on the RTOS either, only on what PMP has to protect.** Neither RTOS adds logic. For the same
  protection, both need the same number of PMP regions and so have the same area.
- **Isolating threads from each other costs area, and only Zephyr can do it on RISC-V.** With 8 regions
  instead of 4 that is 1,342 more core LUTs (+29 %), 1,647 for the whole system (+22 %). With 4 regions it costs RAM
  instead, about 34 KB in our test program.

### Area for the same protection

Core LUTs, with the number of PMP regions:

| What PMP protects | FreeRTOS | Zephyr |
|---|---:|---:|
| Nothing | 3,073 (0 regions) | 3,073 (0 regions) |
| Update agent only | 4,644 (4 regions) | 4,644 (4 regions), not tested |
| Threads from each other and from the kernel | not available on RISC-V | 5,986 (8 regions); 4,644 (4 regions) also works, but needs more than 50 KB of RAM |
| Update agent and threads | not available on RISC-V | 7,257 (12 regions), estimate, not built |

### Why this document compares 4 regions with 8

The two setups we measured are FreeRTOS with the locked update agent (4 regions) and Zephyr with user mode (8 regions).
They do not protect the same thing, so the difference between them is the price of thread isolation, not of Zephyr:

- **FreeRTOS, 4 regions.** FreeRTOS itself uses no PMP. The 3 entries in use belong to the update agent, which locks
  them before FreeRTOS starts. All tasks can still access each other's memory.
- **Zephyr, 8 regions.** User mode isolates threads from each other and from the kernel. It takes 3 to 8 entries,
  depending on the settings (see "What decides the number of regions"). This setup has no update agent.
- **Like for like.** With user mode off, Zephyr does not use PMP, so the update agent could lock its 3 entries as it
  does for FreeRTOS, with 4 regions and the same area. We have not run this combination.

What decides the area is therefore whether we need isolated threads. This is an open question for T1.2. As far as we
have found, AUTH-04 asks only for the update agent to be protected. If that is enough, area is no reason to prefer
either RTOS.

### The two measured setups

| | FreeRTOS + locked update agent | Zephyr user mode, 8 regions |
|---|---:|---:|
| PMP regions (entries used) | 4 (3) | 8 (8) |
| Core | 4,644 LUT, 1,550 FF | 5,986 LUT, 1,702 FF |
| Whole demo system | 7,586 LUT, 6,294 FF | 9,233 LUT, 6,442 FF |
| ML-DSA-65 verify | 7,879,512 cycles | 7,874,619 cycles |
| ML-DSA-65 peak stack | 58,492 B | 58,388 B |

## Setup

| | |
|---|---|
| Core | Ibex, RV32IMC, the demo system's configuration (fast multiplier, FPGA register file, 10 performance counters) |
| System | Ibex demo system with our patch: PMP, 256 KiB RAM, software reset |
| Cycles | RTL model, `mcycle` |
| Area | XC7A100T-2 (`xc7a100tftg256-2`), Vivado 2026.1, out of context, after place and route |
| Software | RV32 GCC 16.1.0, `-O2`, the same for both |
| Verify | pq-crystals reference code, unchanged, and our low-memory verify (`lib/mldsa-lowmem`); software only (no accelerator) |

## Area

### By setup

| Setup | PMP regions | Core LUT | Core FF | System LUT | System FF | System slices |
|---|---:|---:|---:|---:|---:|---:|
| Either RTOS, no PMP | 0 | 3,073 | 1,396 | 6,422 | 6,137 | 2,920 |
| **FreeRTOS + locked update agent** | 4 | 4,644 | 1,550 | 7,586 | 6,294 | 3,120 |
| Zephyr + locked update agent, no user mode (not tested) | 4 | 4,644 | 1,550 | 7,586 | 6,294 | 3,120 |
| Zephyr user mode, smallest | 4 | 4,644 | 1,550 | 7,586 | 6,294 | 3,120 |
| **Zephyr user mode, 8 regions** | 8 | 5,986 | 1,702 | 9,233 | 6,442 | 3,571 |
| Zephyr user mode + update agent (estimate, not built) | 12 | 7,257 | 1,854 | 10,608 | 6,595 | 3,897 |
| For reference | 16 | 9,078 | 2,006 | 12,037 | 6,749 | 4,274 |

Every row uses 10 DSPs. The system also uses 64 RAMB36 for its 256 KiB RAM, with or without PMP. The A100T has 63,400
LUTs, so the FreeRTOS system fills 12 % and the Zephyr system 15 %.

### What decides the number of regions

FreeRTOS does not use PMP on RISC-V; only its ARM ports support memory protection. The update agent sets and locks 3
entries before FreeRTOS starts: trust anchor (read-only), agent code (read, execute), agent data (no access).

Zephyr without user mode and stack guards needs none. With user mode, it needs enough entries for the thread that
needs the most. Threads share the entries, because Zephyr rewrites them at every switch, so **the number of threads
does not matter**. These things do:

| What | Entries with power-of-two alignment | Entries without it |
|---|---:|---:|
| Kernel and application code (read, execute) | 1 | 1-2 |
| Stack of the running user thread | 1 | 1-2 |
| Each memory partition the thread may use (shared buffers, a peripheral) | 1 | 1-2 |
| Data execution prevention (on by default from 8 regions) | 2 | 2 |
| Interrupt stack guard (optional) | 1 | 1-2 |
| Null pointer detection (optional) | 1 | 1 |

- **Alignment trades RAM for entries.** One PMP entry covers a block whose size is a power of two and whose address is
  a multiple of it. Any other block takes two entries (start and end). With
  `CONFIG_PMP_POWER_OF_TWO_ALIGNMENT=y` Zephyr pads every block to fit one entry.
- **The hardware size comes in steps.** Zephyr handles entries in groups of 4, so we build 4, 8, 12 or 16.

Entries our programs used, as reported by Zephyr:

| Program | Regions | Aligned | Entries used | Result |
|---|---:|---|---:|---|
| ML-DSA verify in a user thread, 1 partition | 8 | no | 8 | pass, none free |
| ML-DSA verify in a user thread, 1 partition | 4 | yes | 3 | pass, 1 free; no data execution prevention |
| Isolation test, 1 partition, stack guard | 8 | yes | 6 | pass, 2 free |
| Isolation test, 1 partition | 4 | no | - | fails, no entry left for the partition |

So 4 regions are enough for user threads with one or two partitions, but our verify then misses the 50 KB RAM limit. 8 regions are needed for data execution
prevention or for more partitions. Adding the locked update agent takes 3 more entries and a code change, because
Zephyr writes its entries from entry 0, where the agent's locked entries are.

### Where the area goes

Core LUTs per module, from synthesis that keeps the module boundaries. These totals are a little higher than above.

| Module | No PMP | 4 regions (update agent) | 8 regions (Zephyr user mode) |
|---|---:|---:|---:|
| PMP checker | 0 | 1,290 | 2,723 |
| CSRs, with the PMP registers | 1,214 | 1,564 | 1,394 |
| ALU, multiplier, divider | 886 | 886 | 886 |
| Decode, controller | 459 | 461 | 461 |
| Instruction fetch | 427 | 433 | 419 |
| Load/store unit | 154 | 161 | 158 |
| Register file | 109 | 109 | 109 |
| Other | 35 | 35 | 36 |
| **Total** | **3,284** | **4,939** | **6,186** |

System LUTs per block, same method:

| Block | 4 regions (update agent) | 8 regions (Zephyr user mode) |
|---|---:|---:|
| Ibex core | 4,161 | 5,657 |
| Debug module | 1,178 | 1,210 |
| UART | 955 | 956 |
| SPI | 507 | 505 |
| Bus | 446 | 452 |
| PWM | 225 | 238 |
| GPIO | 153 | 154 |
| Timer | 122 | 124 |
| RAM control | 57 | 62 |
| Other | 49 | 51 |
| **Total** | **7,853** | **9,409** |

Almost all the extra area is the PMP checker. Ibex compares every address with every region at once, on two fetch
channels and one data channel. The PMP registers add 38 flip-flops per region.

### Clock

| PMP regions | Core alone | Whole demo system |
|---:|---:|---:|
| 0 | 74.8 MHz | 56.5 MHz |
| 4 (update agent) | 74.3 MHz | 47.6 MHz |
| 8 (Zephyr user mode) | 74.5 MHz | 47.2 MHz |
| 12 | 71.3 MHz | 43.6 MHz |

With PMP the whole system misses its 50 MHz clock on this device, with either RTOS. The slow path runs from the
instruction register through the core to the RAM write enables. 4 and 8 regions reach the same clock: each
value is one Vivado run, and differences of 2-3 MHz are noise.

## ML-DSA verify

The same code verifies a signed update package (88-byte manifest) on both. Each RTOS accepts the valid signature and
rejects one with a flipped bit, for all three parameter sets.

### Cycles

Reference verify. Percentages are relative to FreeRTOS.

| | FreeRTOS task | Zephyr kernel thread, no PMP | Zephyr kernel thread, 8 regions | Zephyr user thread, 8 regions |
|---|---:|---:|---:|---:|
| ML-DSA-44 | 4,683,204 | 4,689,398 (+0.13 %) | 4,719,446 (+0.77 %) | 4,723,207 (+0.85 %) |
| ML-DSA-65 | 7,879,512 | 7,822,718 (-0.72 %) | 7,870,265 (-0.12 %) | 7,874,619 (-0.06 %) |
| ML-DSA-87 | 13,422,969 | 13,338,924 (-0.63 %) | 13,403,413 (-0.15 %) | 13,408,947 (-0.10 %) |

- The sign of the difference changes between parameter sets and builds, so neither RTOS is faster. Code placement,
  timer interrupts and the timing method are the likely causes; we did not separate them.
- Isolation is almost free in time: the Zephyr user thread takes 3,800-5,500 cycles more than a kernel thread in the
  same build, under 0.1 %.
- FreeRTOS ran with the update agent's regions locked and a 1 kHz tick. Zephyr is tickless. FreeRTOS cycles are read
  inside the task; Zephyr cycles also include starting the thread and waiting for its end.

### Low-memory verify

`lib/mldsa-lowmem` computes the matrix one row at a time instead of keeping it on the stack. It is the update agent's
default.

| Cycles | FreeRTOS task | Zephyr kernel thread, no PMP | Zephyr user thread, 4 regions | Zephyr user thread, 8 regions |
|---|---:|---:|---:|---:|
| ML-DSA-44 | 4,682,938 | 4,679,427 | 4,698,932 | 4,723,166 |
| ML-DSA-65 | 7,878,005 | 7,868,648 | 7,896,714 | 7,871,748 |
| ML-DSA-87 | 13,421,093 | 13,396,554 | 13,436,674 | 13,409,551 |

All within 0.9 % of the reference verify on FreeRTOS, so the times below hold for both. Each run accepts the valid
signature and rejects the one with a flipped bit.

### Verify in the update agent

In the FreeRTOS setup the check that matters for updates runs in the update agent, before FreeRTOS starts. It takes
the same time as in a task:

| | Update agent | FreeRTOS task | Difference |
|---|---:|---:|---:|
| ML-DSA-44 | 4,664,274 | 4,683,204 | +0.41 % |
| ML-DSA-65 | 7,849,679 | 7,879,512 | +0.38 % |
| ML-DSA-87 | 13,358,444 | 13,422,969 | +0.48 % |

### Time

Milliseconds. **Bold** misses the 150 ms of PERF-02. FreeRTOS is the task with 4 regions, Zephyr the user thread with 8.

| | FreeRTOS, system Fmax (47.6 MHz) | Zephyr, system Fmax (47.2 MHz) | FreeRTOS, 50 MHz | Zephyr, 50 MHz | FreeRTOS, core Fmax (74.3 MHz) | Zephyr, core Fmax (74.5 MHz) |
|---|---:|---:|---:|---:|---:|---:|
| ML-DSA-44 | 98 | 100 | 94 | 94 | 63 | 63 |
| ML-DSA-65 | **166** | **167** | **158** | **158** | 106 | 106 |
| ML-DSA-87 | **282** | **284** | **268** | **268** | **181** | **180** |

- On the A100T at a clock the whole system reaches, only ML-DSA-44 is under 150 ms. The RTOS choice does not change this.
- ML-DSA-65 needs about 53 MHz to meet 150 ms, ML-DSA-87 about 90 MHz.
- The core Fmax columns apply only if the rest of the system can run at that clock. A faster device may allow it; we
  have not measured one.

### RAM

PERF-01 limits the peak RAM of the **whole update process** to 50 KB, so the stack alone is not the number to compare.

Peak stack of the thread that runs the verify, in bytes:

| | Reference, FreeRTOS | Reference, Zephyr user thread | Low-memory, FreeRTOS | Low-memory, Zephyr user thread |
|---|---:|---:|---:|---:|
| ML-DSA-44 | 36,956 | 36,852 | 9,388 | 9,284 |
| ML-DSA-65 | 58,492 | 58,388 | 10,364 | 10,260 |
| ML-DSA-87 | 93,580 | 93,476 | 12,428 | 12,324 |

RAM of the running test program: verify stack, the package (manifest, public key, signature: 3,820 / 5,352 / 7,308 B)
and everything else the RTOS and the program write to (kernel data, other stacks). **Bold** is above 50 KB:

| KB (1,000 bytes) | Reference, FreeRTOS | Reference, Zephyr, no user mode | Reference, Zephyr user thread, 8 regions | Low-memory, FreeRTOS | Low-memory, Zephyr, no user mode | Low-memory, Zephyr user thread, 8 regions |
|---|---:|---:|---:|---:|---:|---:|
| ML-DSA-44 | **53.1** | 46.1 | 49.2 | 25.5 | 18.6 | 21.7 |
| ML-DSA-65 | **76.2** | **69.2** | **72.3** | 28.0 | 21.1 | 24.2 |
| ML-DSA-87 | **113.2** | **106.2** | **109.4** | 32.1 | 25.1 | 28.2 |

- Calculated from the measured peak stack and the sizes in the ELF file, as if the verify stack were exactly as large
  as its peak. A product needs some margin on top.
- Besides the verify stack and the package, FreeRTOS takes 12.3 KB here, Zephyr 5.4 KB, or 8.6 KB with user mode. This
  is how our test programs are configured (the FreeRTOS one has a 4 KB control task and a 4 KB interrupt stack), not a
  limit of either RTOS.
- **Zephyr user thread with 4 regions: 52.4 / 54.0 / 55.9 KB with the low-memory verify**, above the limit for all
  three parameter sets, because of the padding for alignment. This counts the full 16 KB stack block, which cannot be
  trimmed, and the gaps between aligned blocks (6.5 KB). The whole program, with code, takes 119 KB instead of
  84-87 KB.
- **Not included:** code (about 30-55 KB, in RAM on the demo system, in flash on a product), the buffer for the download, and
  the stored new image. The peak of a complete update is not measured yet.
- In the FreeRTOS design the update agent does the check that counts, before FreeRTOS starts. Its stack and the package
  take 13.2 / 15.7 / 19.8 KB with the low-memory verify.

## What is not compared

- **Update agent with Zephyr.** Not run, with or without user mode. The rows above for it follow from the number of
  entries.
- **Full update check on Zephyr.** The FreeRTOS setup also checks the image hash, the key hash and the security version
  before starting the application. Zephyr runs only the signature check so far.
- **Peak RAM of a complete update,** with download and storage of the new image.
- **FPGA.** Cycles are from the RTL model and area from Vivado; neither system has run on a board.
- **Context switches.** We have numbers for both, but from different primitives and debug settings, so they are not
  comparable (see `zephyr/README.md`).

## Reproduce

```sh
# area: regions 0, 4, 8, 12 or 16 (Vivado on PATH); HIER=1 for the breakdown per module
scripts/synth_demo.sh 4
SET="RegFile=ibex_pkg::RegFileFPGA MHPMCounterNum=10 DbgTriggerEn=1 PMPEnable=1 PMPNumRegions=4" scripts/synth_ibex.sh small

# models
scripts/build_sim.sh demo-pmp; scripts/build_sim.sh demo-pmp8

# ML-DSA verify, DILITHIUM_MODE = 2, 3 or 5 for ML-DSA-44, 65 or 87
PMP_LOCK=1 DILITHIUM_MODE=3 scripts/build.sh ibex-demo-system mldsa-verify PMP_LOCK=1 DILITHIUM_MODE=3
PMP_LOCK=1 DILITHIUM_MODE=3 scripts/run_sim.sh mldsa-verify demo-pmp
VARIANT=65-user scripts/build_zephyr.sh mldsa-verify -DDILITHIUM_MODE=3 -DEXTRA_CONF_FILE=user.conf
scripts/run_sim.sh zephyr-mldsa-verify-65-user demo-pmp8
# low-memory verify: add -DMLDSA_VERIFY=lowmem; with 4 regions also
#   -DCONFIG_PMP_SLOTS=4 -DCONFIG_PMP_POWER_OF_TWO_ALIGNMENT=y, and run on demo-pmp
```

| Data | Where |
|---|---|
| Area | `results/area_totals.csv`, `results/area_modules.csv`, reports in `results/synth/demo-*` |
| Verify on FreeRTOS | `results/logs/demo-pmp_mldsa-verify_pmplock*.log` |
| Verify in the update agent | `results/logs/demo-pmp_hello_pmplock*_ref.log` |
| Verify on Zephyr | `results/logs/demo-pmp*_zephyr-mldsa-verify-*.log` |
| Zephyr isolation test | `results/logs/demo-pmp*_zephyr-usermode*.log` |
