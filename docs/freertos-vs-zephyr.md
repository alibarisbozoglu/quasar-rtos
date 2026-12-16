# FreeRTOS and Zephyr on Ibex: area and ML-DSA verify

Measured 2026-12-16 on the Ibex demo system. FreeRTOS V11.3.3, Zephyr v4.5.0.

## Summary

- **Verify speed does not depend on the RTOS.** The cycle counts differ by less than 1 % for every ML-DSA parameter set.
- **Area does not depend on the RTOS either, only on what PMP has to protect.** Neither RTOS adds logic. For the same
  protection, both need the same number of PMP regions and so have the same area.
- **Isolating threads from each other costs area, and only Zephyr can do it on RISC-V.** It takes 8 regions instead of
  4: 1,342 more core LUTs (+29 %), 1,647 for the whole system (+22 %).

### Area for the same protection

Core LUTs, with the number of PMP regions:

| What PMP protects | FreeRTOS | Zephyr |
|---|---:|---:|
| Nothing | 3,073 (0 regions) | 3,073 (0 regions) |
| Update agent only | 4,644 (4 regions) | 4,644 (4 regions), not tested |
| Threads from each other and from the kernel | not available on RISC-V | 5,986 (8 regions); 4,644 (4 regions) is possible but tight |
| Update agent and threads | not available on RISC-V | 7,257 (12 regions), estimate, not built |

### Why this document compares 4 regions with 8

The two setups we measured are FreeRTOS with the locked update agent (4 regions) and Zephyr with user mode (8 regions).
They do not protect the same thing, so the difference between them is the price of thread isolation, not of Zephyr:

- **FreeRTOS, 4 regions.** FreeRTOS itself uses no PMP. The 3 entries in use belong to the update agent, which locks
  them before FreeRTOS starts. All tasks can still access each other's memory.
- **Zephyr, 8 regions.** User mode isolates threads from each other and from the kernel, with 5-6 entries. Zephyr
  handles entries in groups of 4, so the next size is 8. This setup has no update agent.
- **Like for like.** With user mode off, Zephyr does not use PMP, so the update agent could lock its 3 entries as it
  does for FreeRTOS, with 4 regions and the same area. We have not run this combination.

What decides the area is therefore whether we need isolated threads. This is an open question for T1.2. As far as we
have found, AUTH-04 asks only for the update agent to be protected. If that is enough, area is no reason to prefer
either RTOS.

### The two measured setups

| | FreeRTOS + locked update agent | Zephyr user mode, default settings |
|---|---:|---:|
| PMP regions (entries used) | 4 (3) | 8 (5-6) |
| Core | 4,644 LUT, 1,550 FF | 5,986 LUT, 1,702 FF |
| Whole demo system | 7,586 LUT, 6,294 FF | 9,233 LUT, 6,442 FF |
| ML-DSA-65 verify | 7,879,495 cycles | 7,875,084 cycles |
| ML-DSA-65 peak stack | 58,492 B | 58,388 B |

## Setup

| | |
|---|---|
| Core | Ibex, RV32IMC, the demo system's configuration (fast multiplier, FPGA register file, 10 performance counters) |
| System | Ibex demo system with our patch: PMP, 256 KiB RAM, software reset |
| Cycles | RTL model, `mcycle` |
| Area | XC7A100T-2 (`xc7a100tftg256-2`), Vivado 2026.1, out of context, after place and route |
| Software | RV32 GCC 16.1.0, `-O2`, the same for both |
| Verify | pq-crystals reference code, unchanged, software only (no accelerator) |

## Area

### By setup

| Setup | PMP regions | Core LUT | Core FF | System LUT | System FF | System slices |
|---|---:|---:|---:|---:|---:|---:|
| Either RTOS, no PMP | 0 | 3,073 | 1,396 | 6,422 | 6,137 | 2,920 |
| **FreeRTOS + locked update agent** | 4 | 4,644 | 1,550 | 7,586 | 6,294 | 3,120 |
| Zephyr + locked update agent, no user mode (not tested) | 4 | 4,644 | 1,550 | 7,586 | 6,294 | 3,120 |
| Zephyr user mode, smallest | 4 | 4,644 | 1,550 | 7,586 | 6,294 | 3,120 |
| **Zephyr user mode, default settings** | 8 | 5,986 | 1,702 | 9,233 | 6,442 | 3,571 |
| Zephyr user mode + update agent (estimate, not built) | 12 | 7,257 | 1,854 | 10,608 | 6,595 | 3,897 |
| For reference | 16 | 9,078 | 2,006 | 12,037 | 6,749 | 4,274 |

Every row uses 10 DSPs. The system also uses 64 RAMB36 for its 256 KiB RAM, with or without PMP. The A100T has 63,400
LUTs, so the FreeRTOS system fills 12 % and the Zephyr system 15 %.

### Why each setup needs that many regions

| Entry | FreeRTOS + update agent | Zephyr user mode, 8 regions |
|---|---:|---:|
| Trust anchor (read-only) | 1 | - |
| Update agent code (read, execute) | 1 | - |
| Update agent data (no access) | 1 | - |
| Kernel and application code (read, execute) | - | 1 |
| Stack of the running user thread | - | 1 |
| Memory partition of the thread | - | 1 each, up to 3-4 |
| Interrupt stack guard | - | 0-1 |
| Data execution prevention | - | 2 |
| **Used with one partition** | **3** | **5-6** |

- FreeRTOS does not use PMP on RISC-V; only its ARM ports support memory protection. The update agent sets and locks
  the 3 entries before FreeRTOS starts.
- Zephyr rewrites its entries when it switches threads.
- Zephyr with 4 regions passes our isolation test only with `CONFIG_PMP_POWER_OF_TWO_ALIGNMENT=y`. It then has room for
  1-2 partitions per domain, and the test image grows from about 50 KB to 75 KB of RAM.
- Zephyr with the update agent needs a code change: Zephyr writes its entries from entry 0, where the agent's locked
  entries are.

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

Percentages are relative to FreeRTOS.

| | FreeRTOS task | Zephyr kernel thread, no PMP | Zephyr kernel thread, 8 regions | Zephyr user thread, 8 regions |
|---|---:|---:|---:|---:|
| ML-DSA-44 | 4,682,945 | 4,689,633 (+0.14 %) | 4,719,700 (+0.78 %) | 4,723,458 (+0.87 %) |
| ML-DSA-65 | 7,879,495 | 7,823,145 (-0.72 %) | 7,870,731 (-0.11 %) | 7,875,084 (-0.06 %) |
| ML-DSA-87 | 13,423,215 | 13,338,602 (-0.63 %) | 13,403,130 (-0.15 %) | 13,408,660 (-0.11 %) |

- The sign of the difference changes between parameter sets and builds, so neither RTOS is faster. Code placement,
  timer interrupts and the timing method are the likely causes; we did not separate them.
- Isolation is almost free in time: the Zephyr user thread takes 4,000-6,000 cycles more than a kernel thread in the
  same build, under 0.1 %.
- FreeRTOS ran with the update agent's regions locked and a 1 kHz tick. Zephyr is tickless. FreeRTOS cycles are read
  inside the task; Zephyr cycles also include starting the thread and waiting for its end.

### Verify in the update agent

In the FreeRTOS setup the check that matters for updates runs in the update agent, before FreeRTOS starts. It takes
the same time as in a task:

| | Update agent | FreeRTOS task | Difference |
|---|---:|---:|---:|
| ML-DSA-44 | 4,664,274 | 4,682,945 | +0.40 % |
| ML-DSA-65 | 7,849,679 | 7,879,495 | +0.38 % |
| ML-DSA-87 | 13,358,444 | 13,423,215 | +0.48 % |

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

Peak stack in bytes. The package holds the manifest, public key and signature.

| | FreeRTOS task | Zephyr kernel thread | Zephyr user thread | Package | FreeRTOS, stack + package | Zephyr user, stack + package |
|---|---:|---:|---:|---:|---:|---:|
| ML-DSA-44 | 36,956 | 36,912 | 36,852 | 3,820 | 40.8 KB | 40.7 KB |
| ML-DSA-65 | 58,492 | 58,447 | 58,388 | 5,352 | 63.8 KB | 63.7 KB |
| ML-DSA-87 | 93,580 | 93,536 | 93,476 | 7,308 | 100.9 KB | 100.8 KB |

The RTOS makes no difference here either. Against the 50 KB of PERF-01, only ML-DSA-44 fits. These numbers are the
verify only, without the RTOS's own RAM or the separate kernel stack of a Zephyr user thread. A stack-optimized verify would reduce them on both.

## What is not compared

- **Update agent with Zephyr.** Not run, with or without user mode. The rows above for it follow from the number of
  entries.
- **Full update check on Zephyr.** The FreeRTOS setup also checks the image hash, the key hash and the security version
  before starting the application. Zephyr runs only the signature check so far.
- **ML-DSA verify on Zephyr with 4 regions.** Only the isolation test ran with 4.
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
```

| Data | Where |
|---|---|
| Area | `results/area_totals.csv`, `results/area_modules.csv`, reports in `results/synth/demo-*` |
| Verify on FreeRTOS | `results/logs/demo-pmp_mldsa-verify_pmplock*.log` |
| Verify in the update agent | `results/logs/demo-pmp_hello_pmplock*_ref.log` |
| Verify on Zephyr | `results/logs/demo-pmp*_zephyr-mldsa-verify-*.log` |
| Zephyr isolation test | `results/logs/demo-pmp*_zephyr-usermode*.log` |
