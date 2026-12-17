# FreeRTOS and Zephyr on Ibex: area and ML-DSA-44 verify

Measured 2026-12-16 and 2026-12-17 on the Ibex demo system. FreeRTOS V11.3.3, Zephyr v4.5.0. The main numbers are for **ML-DSA-44**;
ML-DSA-65 and 87 are in separate tables. Every verify is the **pq-crystals reference code**.

Background: [what is in the demo system](demo-system.md), [how PMP works](pmp.md).

## Summary

- **Verify speed does not depend on the RTOS.** ML-DSA-44 verify takes 4.69 million cycles on FreeRTOS and 4.69-4.72 million on
  Zephyr, less than 1 % apart.
- **ML-DSA-44 meets the 150 ms limit on both devices:** 98-100 ms on the A100T and 68-70 ms on the K160T. ML-DSA-65 meets it only on
  the K160T.
- **Area does not depend on the RTOS either, only on the number of PMP entries.** For the same protection both need the same
  number.
- **Isolating threads from each other costs area, and only Zephyr can do it on RISC-V.** Alone it takes 8 entries in our test.
  Together with the locked update agent it takes 8 with small, aligned threads, or 12.

## Results at a glance

| | FreeRTOS + locked update agent | Zephyr user mode | Zephyr user mode + locked update agent |
|---|---:|---:|---:|
| PMP entries built (used by the verify run) | 4 (3) | 8 (8) | 12 (11) |
| ML-DSA-44 verify, cycles | 4,686,695 | 4,723,207 | 4,723,275 |
| Peak stack of the verify | 37,180 B | 36,852 B | 36,852 B |
| **A100T** core LUT | 4,644 | 5,986 | 7,257 |
| A100T system LUT | 7,586 | 9,233 | 10,608 |
| A100T system clock | 47.6 MHz | 47.2 MHz | 43.6 MHz |
| A100T verify time | 98 ms | 100 ms | 108 ms |
| **K160T** core LUT | 4,581 | 5,972 | 7,245 |
| K160T system LUT | 7,825 | 9,475 | 10,746 |
| K160T system clock | 66.7 MHz | 69.2 MHz | 62.3 MHz |
| K160T verify time | 70 ms | 68 ms | 76 ms |

These setups do not protect the same thing. The first protects only the update agent; FreeRTOS tasks can still access each
other's memory. The second isolates threads but has no update agent. The third does both.

## Setup

| | |
|---|---|
| Core | Ibex, RV32IMC, the demo system's configuration (fast multiplier, FPGA register file, 10 performance counters) |
| System | Ibex demo system with our patch: PMP, 256 KiB RAM, software reset |
| Cycles | RTL simulation, `mcycle` |
| Area and clock | XC7A100T-2 (`xc7a100tftg256-2`) and XC7K160T-2 (`xc7k160tfbg676-2`), Vivado 2026.1, out of context, after place and route |
| Software | RV32 GCC 16.1.0, `-O2`, the same for both |
| Verify | pq-crystals reference code, unchanged; software only (no accelerator) |

## PMP entries per setup

An entry is a hardware slot for one address range; a protected region takes one or two ([pmp.md](pmp.md)).

| What PMP protects | FreeRTOS | Zephyr | Tested |
|---|---:|---:|---|
| Nothing | 0 | 0 | both |
| Update agent only | 4 | 4 | both |
| Threads from each other and from the kernel | not available on RISC-V | 8 | yes |
| Both | not available on RISC-V | 8 or 12 | yes, both sizes |

**User mode and the update agent together need more entries than either alone:** the agent's 3 stay locked, and Zephyr's come on top.

| Zephyr behind the locked update agent | Entries used | Result |
|---|---:|---|
| No user mode, ML-DSA-44 verify in a kernel thread | 3 of 4 | pass |
| User mode, small threads, memory aligned to powers of two | 8 of 8 | pass: 20 isolation checks, none free |
| User mode, ML-DSA-44 verify in a user thread, not aligned | 11 of 12 | pass |

In the 8-entry run, user threads and the kernel itself were refused when they tried to read the agent's secret or write its data,
code and trust anchor, and the kernel could not switch the lock off. This needs a small patch to Zephyr, off by default
(`zephyr/patches/`).

8 entries leave room for only one memory partition per thread. The verify thread does not fit that way: aligning its 37 KB stack
makes the program larger than the RAM. In a product the verify would run in the update agent, so the application's threads could
be small.

## Threads

The number of threads does not change the number of entries, because Zephyr rewrites them at every switch. What counts is the
thread that needs the most regions.

**In our tests:**

| Program | Threads |
|---|---|
| FreeRTOS `mldsa-verify` | control task, verify task, plus FreeRTOS's own idle task |
| FreeRTOS `ota-update` | one task that receives the update, plus idle and timer |
| Zephyr `mldsa-verify` | `main` (kernel), verify thread (kernel or user mode), idle |
| Zephyr `usermode` | `main` (kernel), one user thread per check, idle |

The update agent is not a thread. It runs alone at boot, before the RTOS.

**In a product (our proposal, T1.2 does not define threads):**

| Thread | Mode with Zephyr | Needs access to |
|---|---|---|
| Network and TLS | user | its stack, network buffers, TLS keys |
| Update download: receives the image, writes it to storage | user | its stack, the download buffer shared with the network thread |
| Application: the device's normal function | user | its stack, its data, perhaps one peripheral |
| Drivers, idle | kernel | everything except the update agent |

A user thread with two shared buffers or peripherals needs: code 1, stack 1, partitions 2, data execution prevention 2, so 6
aligned entries, or **9 with the update agent: 12 entries in hardware**. With one partition, 8 are enough. FreeRTOS would run the same
tasks without isolation between them, with 4 entries.

## Area

LUTs for the core alone and the whole demo system:

| PMP entries | A100T core | A100T system | K160T core | K160T system |
|---:|---:|---:|---:|---:|
| 0 | 3,073 | 6,422 | 3,032 | 6,593 |
| **4** | 4,644 | 7,586 | 4,581 | 7,825 |
| **8** | 5,986 | 9,233 | 5,972 | 9,475 |
| **12** | 7,257 | 10,608 | 7,245 | 10,746 |
| 16 | 9,078 | 12,037 | 9,037 | 12,168 |

Flip-flops are the same on both devices:

| PMP entries | Core | System |
|---:|---:|---:|
| 0 | 1,396 | 6,137 |
| 4 | 1,550 | 6,294 |
| 8 | 1,702 | 6,442 |
| 12 | 1,854 | 6,595 |
| 16 | 2,006 | 6,749 |

- Every row uses 10 DSPs, and the system 64 RAMB36 for its 256 KiB RAM.
- The two devices have the same kind of LUTs, so the core's area is nearly the same. The K160T systems are 1-3 % larger because
  we synthesised them for a faster clock (10 ns instead of 20 ns). With 10 ns the A100T system with 4 entries also grows, to 7,906.
- The system with 12 entries fills 17 % of the A100T's 63,400 LUTs and 11 % of the K160T's 101,400.
- Almost all the extra area is the PMP checker. Breakdown per module: [rtos-area.md](rtos-area.md).

## Clock

| PMP entries | A100T core | A100T system | K160T core | K160T system |
|---:|---:|---:|---:|---:|
| 0 | 74.8 MHz | 56.5 MHz | 106.2 MHz | 98.9 MHz |
| 4 | 74.3 MHz | 47.6 MHz | 114.8 MHz | 66.7 MHz |
| 8 | 74.5 MHz | 47.2 MHz | 108.4 MHz | 69.2 MHz |
| 12 | 71.3 MHz | 43.6 MHz | 109.5 MHz | 62.3 MHz |
| 16 | 74.3 MHz | 44.9 MHz | 105.9 MHz | 64.6 MHz |

- **Use the system columns.** The core alone leaves out the path to the RAM and peripherals, which is the slow one with PMP.
- **With PMP the A100T system misses its 50 MHz clock**, with either RTOS. The K160T reaches 50 MHz with every PMP size.
- PMP lowers the system clock by about 16-23 % on the A100T and 30-37 % on the K160T.
- Each value is one Vivado run. Differences of a few MHz are noise: 8 entries are not really faster than 4.
- The clock target hardly matters: with 10 ns instead of 20 ns, the A100T system reaches 48.9 MHz (4 entries) and 48.4 MHz (8).

## ML-DSA verify

The same code verifies a signed update package (88-byte manifest). Every run accepts the valid signature and rejects one with a flipped
bit.

### ML-DSA-44

| Where the verify runs | PMP entries | Cycles | Compared with FreeRTOS | Peak stack |
|---|---:|---:|---:|---:|
| FreeRTOS task | 4 (agent locked) | 4,686,695 | - | 37,180 B |
| Zephyr kernel thread | 0 | 4,689,398 | +0.06 % | 36,912 B |
| Zephyr kernel thread | 8 | 4,719,446 | +0.70 % | 36,944 B |
| Zephyr user thread | 8 | 4,723,207 | +0.78 % | 36,852 B |
| Zephyr user thread behind the update agent | 12 (agent locked) | 4,723,275 | +0.78 % | 36,852 B |
| Update agent, at boot | 4 | 4,664,274 | -0.48 % | 37,204 B |

- User mode costs under 0.1 %: 3,800 cycles more than a kernel thread in the same build.
- The other differences come from code placement, timer interrupts and the way time is taken. Neither RTOS is faster.

### ML-DSA-65 and ML-DSA-87

| | FreeRTOS task | Zephyr kernel thread, no PMP | Zephyr kernel thread, 8 entries | Zephyr user thread, 8 entries | Update agent |
|---|---:|---:|---:|---:|---:|
| ML-DSA-65, cycles | 7,886,808 | 7,822,718 | 7,870,265 | 7,874,619 | 7,849,679 |
| ML-DSA-65, peak stack | 58,716 B | 58,448 B | 58,480 B | 58,388 B | 58,740 B |
| ML-DSA-87, cycles | 13,423,052 | 13,338,924 | 13,403,413 | 13,408,947 | 13,358,444 |
| ML-DSA-87, peak stack | 93,580 B | 93,536 B | 93,568 B | 93,476 B | 93,588 B |

### Time

Milliseconds at the clock the whole system reaches. **Bold** misses the 150 ms of PERF-02. FreeRTOS with 4 entries, Zephyr user
thread with 8.

| | A100T, FreeRTOS (47.6 MHz) | A100T, Zephyr (47.2 MHz) | K160T, FreeRTOS (66.7 MHz) | K160T, Zephyr (69.2 MHz) | Clock needed for 150 ms |
|---|---:|---:|---:|---:|---:|
| **ML-DSA-44** | 98 | 100 | 70 | 68 | 31.5 MHz |
| ML-DSA-65 | **166** | **167** | 118 | 114 | 52.6 MHz |
| ML-DSA-87 | **282** | **284** | **201** | **194** | 89.5 MHz |

### RAM

PERF-01 limits the peak RAM of the whole update process to 50 KB. Meeting it is not a goal yet, and a low-memory verify is planned
for later. For reference, the running test program needs, without its code (KB = 1,000 bytes):

| | FreeRTOS | Zephyr, no user mode | Zephyr user thread, 8 entries |
|---|---:|---:|---:|
| **ML-DSA-44** | 46.3 | 46.1 | 49.2 |
| ML-DSA-65 | 69.4 | 69.2 | 72.3 |
| ML-DSA-87 | 106.2 | 106.2 | 109.4 |

- This is the peak verify stack, the package (3,820 / 5,352 / 7,308 B), and the RTOS's own data and stacks. Code, the download buffer
  and the stored image are not included.
- **Without user mode, both need the same RAM,** to within 0.2 KB. Both tests use the same stack sizes:

  | Stack | Both |
  |---|---:|
  | Verify task or thread, allocated (ML-DSA-44 / 65 / 87) | 40 / 62 / 96 KiB |
  | Control task (FreeRTOS), `main` thread (Zephyr) | 2 KiB |
  | Interrupts | 2 KiB |
  | Idle | 512 B |

  The totals count the verify stack at its measured peak and the other stacks at their full size. The FreeRTOS test has no timer task, because it uses no
  software timers; an application that does needs one more stack.
- In the update agent, stack and package take 41.0 KB for ML-DSA-44.
- Why the system has 256 KiB, and what PMP adds: [demo-system.md](demo-system.md), [pmp.md](pmp.md).

## Would a board run change this?

The cycle counts should stay the same, because the board would run the same RTL with the same one-cycle RAM. The time in ms would
follow the clock we can really use, and the area would be slightly larger. Details: [demo-system.md](demo-system.md).

## What is not compared

- **Receiving an update on Zephyr.** The full update cycle (receive, check, install, reset) runs only with FreeRTOS.
- **Peak RAM of a complete update,** with download and storage of the new image.
- **FPGA.** Neither system has run on a board.
- **Context switches.** We have numbers for both, but from different primitives and debug settings, so they are not
  comparable (see `zephyr/README.md`).

## Reproduce

Scripts and file names call the PMP entries "regions", as Ibex does.

```sh
# area, A100T: 0, 4, 8, 12 or 16 entries (Vivado on PATH); HIER=1 for the breakdown per module
scripts/synth_demo.sh 4
# K160T, 10 ns target
SUFFIX=-k160t scripts/synth_demo.sh 4 xc7k160tfbg676-2 10.0
NAME=demo-pmp4-k160t SET="RegFile=ibex_pkg::RegFileFPGA MHPMCounterNum=10 DbgTriggerEn=1 PMPEnable=1 PMPNumRegions=4" \
  scripts/synth_ibex.sh small xc7k160tfbg676-2

# models
scripts/build_sim.sh demo-pmp; scripts/build_sim.sh demo-pmp8; scripts/build_sim.sh demo-pmp12

# ML-DSA-44 verify (DILITHIUM_MODE=3 or 5 for ML-DSA-65 or 87)
scripts/build.sh ibex-demo-system mldsa-verify PMP_LOCK=1
PMP_LOCK=1 scripts/run_sim.sh mldsa-verify demo-pmp
VARIANT=44-user scripts/build_zephyr.sh mldsa-verify -DEXTRA_CONF_FILE=user.conf
scripts/run_sim.sh zephyr-mldsa-verify-44-user demo-pmp8

# Zephyr user mode behind the update agent, 8 entries
VARIANT=8-agent scripts/build_zephyr_agent.sh usermode -DCONFIG_PMP_SLOTS=8 -DCONFIG_PMP_POWER_OF_TWO_ALIGNMENT=y
scripts/run_sim.sh zephyr-usermode-8-agent demo-pmp8
```

For ML-DSA-87 on FreeRTOS add `MLDSA_VERIFY=lowmem`: two reference verifies do not fit in 256 KiB, so the update agent's own check at
boot uses our unofficial low-memory version there. The measured verify is still the reference.

| Data | Where |
|---|---|
| Area and clock | `results/area_totals.csv`, `results/area_modules.csv`, reports in `results/synth/demo-*` |
| Verify in tasks and threads | `results/mldsa_verify.csv` |
| Verify in the update agent | `results/ota_boot.csv` |
| Logs | `results/logs/` |
| Low-memory verify, not used here | `results/lowmem/` |
