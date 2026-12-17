# FreeRTOS on Ibex for QUASAR: what was built, how, and what it showed

This document collects all the work on FreeRTOS and Ibex in this repository, in the order it was done. Each
part says what the question was, what was built to answer it, and what came out. The numbers are from the logs
in [`results/logs/`](../results/logs) and the CSV files in [`results/`](../results), all regenerated together
by `scripts/run_all.sh`. A walkthrough of the platform files themselves is in
[`ibex-simple-system.md`](ibex-simple-system.md).

All runs are Verilator simulations of the unmodified Ibex RTL (lowRISC). Nothing has run on a board yet.

---

## Summary

| Question | Answer |
|---|---|
| Does FreeRTOS run on Ibex without changes? | Yes. The stock FreeRTOS V11.3.3 RISC-V port, unchanged; about 400 lines of platform code. A task round trip (2 context switches) costs 1,086 cycles on Ibex `small`, 782 on `maxperf`. |
| Do we need U-mode tasks with per-task PMP? | No WP1 document asks for it. T1.2 AUTH-04 needs one boundary, update agent against everything else, and a boot agent behind **locked** PMP gives that with FreeRTOS unchanged. (FreeRTOS has no PMP support on RISC-V; Zephyr does, if it is ever needed.) |
| Does locked PMP really protect the agent from FreeRTOS? | Yes, in every test: reads, writes and jumps from any task are refused, at the edges and at every word, and the lock cannot be undone from software. |
| What does PMP cost in hardware? | About 355 LUT per region. 4 regions (enough here): +1,419 LUT (+40 %), −0.9 % Fmax. 16 regions: +5,702 LUT, −12.5 % Fmax. |
| Can the device verify an ML-DSA-signed image within the T1.2 limits? | Yes, with our low-memory verifier: ML-DSA-65 verify 5.97 M cycles on `maxperf` (119 ms at 50 MHz; PERF-02 is < 150 ms), 15.7 KB of RAM in total (PERF-01 is < 50 kB). The reference verify needs 58.5 KB of stack and breaks PERF-01 on its own. |
| Does a complete over-the-air update work? | Yes, on the Ibex demo system: receive over the UART, stage, reset, check, install. Tampered, re-signed-with-another-key and rollback updates are rejected, and the old version keeps running. |
| What does the SoC need for that? | PMP, and a reset that software can trigger. The stock demo system has neither; a small RTL patch adds both. |

---

## 1. FreeRTOS on the Ibex Simple System

**Question.** Can FreeRTOS run on Ibex, and what does a context switch cost?

**What was built.** `platforms/ibex-simple-system/`, for Ibex's Simple System in Verilator (1 MiB RAM, a
console register, an mtime/mtimecmp timer):

- FreeRTOS V11.3.3 and Ibex are pinned submodules, used **unchanged**. Everything Ibex-specific goes through
  the hooks the FreeRTOS RISC-V port provides: `FreeRTOSConfig.h` (timer address, tick rate), the chip
  extensions header (mtime present, no CLINT), the weak trap handlers, and the interrupt-stack symbol.
- A vector table for Ibex's vectored traps that jumps straight to the port's entry points (FreeRTOS V11 added
  these for cores like Ibex), startup code, a linker script, console and exit through SIM_CTRL, and FreeRTOS
  hooks that report any fault, assert or stack overflow and end the run instead of hanging.
- `apps/hello`, a port check run by one controller task: tick timing against `mcycle`, a queue, a software
  timer, preemption, time slicing, a mutex under forced yields. It also measures a notification round trip
  between two tasks (2 context switches).

**Result.** All six checks pass on Ibex `small` and `maxperf`.

| Ibex | Round trip (2 context switches) | Instructions |
|---|---:|---:|
| small | 1,086 cycles | 635 |
| maxperf | 782 cycles | 634 |
| demo system (behaves like small) | 1,086 cycles | 635 |

---

## 2. Do we need U-mode tasks? (analysis)

**Question.** T1.2 AUTH-04 says verification must run "in an isolated update agent (e.g. M-mode with PMP)".
Does that mean FreeRTOS tasks must run in U-mode with per-task PMP?

**Answer.** No. Searching every document in `requirements-files` for privilege, isolation, PMP and RTOS gives
three relevant lines (T1.2 AUTH-04, T1.2 PHY-04, and the T1.3/T1.4 RNG access line), and all three ask for one
boundary: the update agent (and its keys) against everything else. A boot agent that runs first and then
**locks** PMP entries meets it: locked entries bind M-mode too and only a reset clears them, so FreeRTOS can
stay entirely in M-mode, unchanged.

If per-task isolation were ever required (for example TLS keys at run time), FreeRTOS would not be the tool:
its RISC-V port has no MPU/PMP support at all (only the ARM ports do). Zephyr has RISC-V user mode with PMP
upstream. The open question for T1.2 is whether boot-time isolation is enough.

---

## 3. Locked PMP behind FreeRTOS, and how it was tested

**Question.** Does a locked PMP really keep FreeRTOS, in M-mode, away from the agent?

**What was built.** A boot stage that runs before the application and locks PMP entries (now the boot agent,
part 5), and `apps/isolation`, which makes accesses from FreeRTOS tasks and checks the hardware's answer. A
test handler lets an expected fault be recorded instead of ending the run.

The protected regions (current layout):

| PMP entry | Region | Permissions after boot |
|---|---|---|
| 0 | trust anchor (public-key hash, minimum version) | read only |
| 1 | agent code and constants | read and execute (immutable, like a boot ROM) |
| 2 | agent data, device secret, agent stack | no access |

The agent code stays executable because the lock is the agent's last instruction and Ibex checks the next
fetch against the new rules. That gives the application nothing: everything is M-mode anyway and the secrets
stay locked.

**The checks.** A refused access passes only with the right fault type (`mcause` 5 load, 7 store, 1 fetch),
the faulting address in `mtval`, and for a load an untouched destination register.

- Single accesses: read the anchor (allowed), write it, read and write the secret, jump into the data region.
- Tamper: clear the PMP registers and set the rule-locking bypass bit from M-mode; the writes are ignored and
  the secret still faults.
- A second, lower-priority task gets the same faults (no task is special).
- Edges: byte, halfword and word loads and stores at the first and last bytes inside each region and just
  outside it, plus misaligned words across each edge (28 accesses per region).
- Sweep: a load and a store at every word of every region.
- Control: the same app built **without** the lock. Every access then succeeds, which shows the test can see a
  leak.

**Result.** 14/14 checks pass with the lock (Simple System and demo system); without it, all the protection
checks fail.

**Finding.** A misaligned store that straddles a protected edge faults and leaves the protected half alone,
but Ibex still writes the half outside the region (it splits the store into two bus accesses). The RISC-V
spec allows this. Nothing leaks into or out of the region, but fault-handling code must not assume memory next
to a protected region is unchanged.

---

## 4. What PMP costs in hardware

**Question.** How much area and clock speed does PMP cost on Ibex?

**What was built.** `scripts/synth_ibex.sh`: the Ibex core alone, out of context, on the XC7A100T-2 (the
CW305-A100 part), 5 ns clock, Vivado post-route, the same method as the T1.5 core evaluation.

**Result** (`results/ibex_pmp_area.csv`):

| PMP regions | LUT | FF | Fmax | Extra LUT | Fmax change |
|---:|---:|---:|---:|---:|---:|
| none (`maxperf`) | 3,552 | 2,030 | 85.4 MHz | – | – |
| 4 | 4,971 | 2,182 | 84.6 MHz | +1,419 (+40 %) | −0.9 % |
| 8 | 6,458 | 2,334 | 81.6 MHz | +2,906 (+82 %) | −4.4 % |
| 16 (`maxperf-pmp`) | 9,254 | 2,636 | 74.7 MHz | +5,702 (+161 %) | −12.5 % |

About 355 LUT per region: Ibex checks every region in parallel on two instruction-fetch channels and the data
channel. From 8 regions up, the PMP check is the critical path. The agent uses 3 entries, so **4 regions** is
the right configuration. In software, PMP costs no cycles: the locked and unlocked runs are identical.

(Our `maxperf` comes out at 3,552 LUT against 2,914 in the T1.5 workbook. Our wrapper keeps all interrupts and
the debug request as ports; compare the rows with each other.)

**The demo system's Ibex** (`results/ibex_pmp_area_demo.csv`, reports in `results/synth/demo-pmp*`): the same flow
with the demo system's parameters (`small` + `RegFile=FPGA`, `MHPMCounterNum=10`, `DbgTriggerEn=1`; e.g.
`SET="RegFile=ibex_pkg::RegFileFPGA MHPMCounterNum=10 DbgTriggerEn=1 PMPEnable=1" scripts/synth_ibex.sh small`):

| PMP regions | LUT | FF | Fmax | Extra LUT | Fmax change |
|---:|---:|---:|---:|---:|---:|
| none | 3,073 | 1,396 | 74.8 MHz | – | – |
| 4 | 4,644 | 1,550 | 74.3 MHz | +1,571 | −0.7 % |
| 8 | 5,986 | 1,702 | 74.5 MHz | +2,913 | −0.4 % |
| 16 | 9,078 | 2,006 | 74.3 MHz | +6,005 | −0.7 % |

Here the critical path is always the ten performance counters (DSP counters), so PMP does not change Fmax.

---

## 5. ML-DSA verification in the boot agent

**Question.** Can the device check an ML-DSA-signed image before running it, within T1.2's limits
(PERF-01: whole update process < 50 kB RAM; PERF-02: verify < 150 ms)?

### The boot flow

Every build boots through the agent (`lib/boot-agent`) before any application code runs:

```
reset ─ j agent_reset ─► agent, on its own stack in the protected data region
    1. anchor and manifest sane
    2. SHAKE256(public key) = key hash in the anchor            REQ-OTA-KEY-02
    3. security version >= the anchor's minimum                 rollback
    4. SHAKE256-512(image in RAM) = digest in the manifest      AUTH-02/03/05
    5. ML-DSA verify of the manifest, context "QUASAR-OTA-manifest-v1"   AUTH-01/02
    any failure: "agent REJECT <reason>", stop
    6. wipe the agent stack, lock PMP                           AUTH-04
    7. jump to the application
```

- The signed message is a manifest (`lib/ota/ota_format.h`): load address, size and digest of the image, and
  a security version. `tools/ota-sign` signs the linked image after linking and writes the package (manifest,
  public key, signature) and the trust anchor into the ELF. The key is a demo key from a fixed seed.
- The reset vector's single jump is the only application instruction that runs before verification. On a board,
  the boot address would be the agent's own ROM.
- The agent is self-contained: the build fails if it references any code outside its region (it would
  otherwise depend on code that has not been verified yet). It prints without libc.

### The low-memory verifier

The pq-crystals reference verify keeps the whole matrix A and the vectors z, t1, w1 and h in RAM at once:
about 57 KB for ML-DSA-65. That breaks PERF-01 on its own and does not fit a small agent region.
`lib/mldsa-lowmem` computes exactly the same thing one row of the matrix at a time, using the reference
library's own functions: only the transformed z, the challenge, two temporaries and one SHAKE state are live.

It is checked on the host against the reference (`lib/mldsa-lowmem/test`): 1,000 key pairs per parameter set,
about 27,000 valid and corrupted inputs each (bit flips in signature, key, message and context, wrong lengths,
malformed hints, z at the norm bound), **0 mismatches** for ML-DSA-44, -65 and -87.

On Ibex, same key and signature (`apps/mldsa-verify`):

| Core | Verify | Cycles | Peak stack |
|---|---|---:|---:|
| maxperf | reference (pq-crystals) | 5,993,981 | 58,492 B |
| maxperf | low-memory | 5,992,653 | 10,364 B |
| small | reference | 7,879,495 | 58,492 B |
| small | low-memory | 7,877,997 | 10,364 B |

Same cycles, 5.6 times less stack.

### Results

Boot agent, image of 18,656 bytes (`results/ota_boot.csv`):

| Core | ML-DSA | Image digest | ML-DSA verify | Total | Agent stack peak | Package |
|---|---|---:|---:|---:|---:|---:|
| maxperf, PMP locked | 44 | 3.23 M | 3.56 M | 7.02 M | 9,412 B | 3,820 B |
| maxperf, PMP locked | **65** | 3.23 M | **5.97 M** | 9.55 M | **10,388 B** | 5,352 B |
| maxperf, PMP locked | 87 | 3.23 M | 10.15 M | 13.84 M | 12,452 B | 7,308 B |
| small | 65 | 4.35 M | 7.84 M | 12.66 M | 10,388 B | 5,352 B |
| demo system, PMP locked | 65 | 4.35 M | 7.84 M | 12.66 M | 10,388 B | 5,352 B |

(Cycles in millions.)

- **PERF-02.** ML-DSA-65 on `maxperf`: 119 ms at 50 MHz, 71 ms at its 84.6 MHz Fmax; minimum clock for
  150 ms: 39.8 MHz. On `small` and on the demo system's Ibex: 157 ms at 50 MHz, so slightly over; it needs
  52.3 MHz. ML-DSA-87 needs 67.6 MHz on `maxperf`, ML-DSA-44 only 23.7 MHz.
- **PERF-01.** Agent stack plus package: 15.7 KB for ML-DSA-65, 19.8 KB for ML-DSA-87.
- **Image hashing will dominate boot time.** SHAKE256 in C costs about 173 cycles per byte on `maxperf`. A
  256 KiB image takes about 0.9 s at 50 MHz, eight times the signature check. A Keccak accelerator (HORCRUX
  has one) would shorten boot time more than a faster ML-DSA.

Tampered packages (`OTA_TAMPER=…`) are all rejected, and the application never starts:

| Package | Agent's answer |
|---|---|
| one image byte changed after signing | image digest does not match the manifest |
| one signature bit flipped | ML-DSA signature |
| security version changed after signing | ML-DSA signature |
| signed with another key | public key does not match the anchor |
| correctly signed, version below the anchor's minimum | security version too low |

---

## 6. The Ibex demo system and a full over-the-air update

**Question.** Does a real update cycle work, on the SoC that runs on the 7-series boards?

### Porting

`platforms/ibex-demo-system` runs the same agent and apps on the Ibex demo system (128 KiB RAM, UART, timer,
50 MHz), in its own Verilator model. The port is small: the timer has the same register layout at a new
address, the console stays on SIM_CTRL in simulation, and the memory map is rearranged for 128 KiB:

```
0x100000  24 KiB  signed image          0x114000  16 KiB  agent code   (PMP R X)
0x106000  24 KiB  .data, .bss, heaps    0x118000  16 KiB  agent data   (PMP ---)
0x10C000  32 KiB  staging               0x11C000   8 KiB  package
                                        0x11E000   1 KiB  anchor       (PMP R)
                                        0x11F000   4 KiB  stack
```

### What the SoC was missing

The stock demo system has **no PMP**, and **software cannot reset its core** (only the JTAG debug module
can). Installing an update needs both: the agent's lock, and a reset back into the agent, because a locked PMP
clears only on reset. `hw/ibex-demo-system/0001-pmp-and-software-reset.patch` adds PMP with 4 regions and a
reset controller (writing a key to 0x80005000 resets the core and keeps RAM). It is applied to a copy at build
time; the submodule stays unchanged. **A QUASAR SoC with a locked boot agent needs such a reset (or a
watchdog).** The patch also doubles the RAM to 256 KiB, so the update agent can run the reference ML-DSA verify
(about 58 KB of stack): `MLDSA_VERIFY=ref` with `platforms/ibex-demo-system/link-mldsa-ref.ld` (32 KiB agent
code, 128 KiB agent data). ML-DSA-65: 7.85 M cycles, 58.7 KB of stack, so 64.1 KB with the package, above
PERF-01; ML-DSA-44: 37.2 KB of stack; ML-DSA-87: 13.36 M cycles, 93.6 KB of stack.

### The update cycle

1. Version 1 boots (verified, PMP locked) and prints `ota ready`.
2. A host script (`tools/ota-send/send_update.py`) writes the update into the simulated UART: a header with
   sizes and a CRC32, the package, the image. The app stores it in the staging region, checks the CRC, marks
   it pending and triggers the reset controller.
3. The agent finds the pending update and runs every check on the staged copy, including a version check
   against both the anchor's minimum and the running image. Only if all pass does it copy the image and package
   over the active ones (AUTH-05: nothing is written to the active slot before the checks pass); otherwise it
   marks the update rejected and changes nothing. Then it verifies the active image as on every boot, locks PMP
   and starts it.
4. The application reports what happened.

Results (`results/ota_cycles.csv`, image 13,024 bytes):

| Running | Update | Receive at 115,200 baud | Staged check | Outcome |
|---|---|---:|---:|---|
| v1 | v2 | 81.4 M cycles (1.6 s) | 11.3 M | installed, anchor minimum raised to 2; v2 runs and reports it was built as v2 |
| v1 | v2 with a flipped signature bit | 81.3 M | 11.3 M | rejected (signature); v1 keeps running |
| v1 | v2 with a changed image byte | 81.4 M | 3.5 M | rejected (digest); v1 keeps running |
| v3 | v2, correctly signed | 81.3 M | 0.5 M | rejected (version too low); v3 keeps running |
| v3, compromised app | v2, correctly signed | 81.3 M | 0.5 M | rejected (version too low); the device stops |

The active slot is not protected, so a compromised application can lower the version in its own manifest and
stage an older signed update, or write an older signed image there directly. The anchor stops both: the agent
raises its minimum version to every version it boots, and the anchor is read-only for everyone else once PMP is
locked. The last row tests the first case. The changed manifest then fails the boot check too, so the device
stops; it needs a second slot to recover.

---

## 7. Problems found on the way

These were found by the tests and fixed; they are worth knowing because the same mistakes are easy to make on
a real platform.

- **Running `.data` in place broke verification after a reset.** At first the signed image included the
  initialised global variables, and the program used them where they were. Every changed global changed the
  signed bytes, so after a warm reset the image no longer verified. The update test caught it: the rejected
  update was handled correctly, but then the running image failed its own check. Now `.data`'s initial values
  are part of the signed image and are copied to RAM at startup, as they would be from flash. The context
  switch costs the same as before.
- **The compiler deleted the verifier.** In the first build the agent could see the placeholder values of the
  anchor, so GCC decided the check always fails and removed the verification as dead code. The placeholders now
  live in their own file. The code-size and rejection tests would catch this if it came back.
- **The build did not relink after linker-script changes.** For a short time measurements used stale
  binaries. The ELF now depends on the linker script, and `scripts/run_all.sh` rebuilds everything from scratch
  before regenerating the results.
- **A linker-relaxation error** when the image region was too small; the data region's layout now avoids it.
- **Rollback was possible on a device that had never been updated.** The agent raised the anchor's minimum only
  after an install, so a compromised v3 application could claim to be version 0 and install a signed v2. A
  separate review found it. The agent now raises the minimum on every accepted boot, and `OTA_ATTACK=1` tests it.
- **Stale numbers in the documentation** after a code change (found by a separate review). The CSV files are
  now generated from the logs by `scripts/collect_results.py`.

---

## 8. What is not done

- **Board run.** Everything is simulation; the demo system is the step to an Arty or CW305/CW312 board.
- **Fault-attack hardening** of the agent's decisions (REQ-OTA-PHY-01, a MUST): redundant checks, multi-bit
  decision values, control-flow checks. The demo system's agent code region has only about 300 bytes left, so
  it will need a larger region.
- **Persistent version counter.** The anchor's minimum stands in for it. The agent raises it to every version
  it boots, so an older image, staged or written into the active slot, fails the check; only
  the agent can write it (PMP read-only afterwards). It lives in RAM, so it lasts until power-off; on a device
  it would be a monotonic counter in OTP or flash.
- **A/B slots and recovery.** A rejected update keeps the old image, but there is no second copy if the active
  image itself is damaged.
- **Decryption** (CONF-01, a MAY).
- **Open questions for partners.** T1.2: is boot-time isolation enough for AUTH-04? SoC: a software-triggered
  reset is needed.

---

## 9. Where things are

| Path | What |
|---|---|
| `platforms/ibex-simple-system/`, `platforms/ibex-demo-system/` | per-platform code: startup, linker script, FreeRTOS configuration, console |
| `lib/boot-agent/` | the boot agent (shared) |
| `lib/boot-isolation/` | the application side of the lock |
| `lib/mldsa-lowmem/` | low-memory ML-DSA verify and its host test |
| `lib/ota/ota_format.h` | anchor, package, staging and UART stream formats |
| `tools/ota-sign/`, `tools/ota-send/` | host tools: sign an image, send an update into the simulated UART |
| `hw/ibex-demo-system/` | RTL patch: PMP and software core reset |
| `apps/hello`, `apps/isolation`, `apps/mldsa-verify`, `apps/ota-update` | the test programs |
| `synth/`, `scripts/synth_ibex.sh` | the out-of-context Vivado flow |
| `scripts/` | `build_sim.sh`, `build.sh`, `run_sim.sh`, `run_ota.sh`, `run_all.sh`, `collect_results.py` |
| `results/` | logs and CSV files |
| `docs/ibex-simple-system.md` | walkthrough of the platform files |

To reproduce everything: initialise the submodules, build the five Verilator models (`scripts/build_sim.sh
small`, `maxperf`, `maxperf-pmp`, `demo`, `demo-pmp`; for the Zephyr runs also `demo-pmp8` and
`demo-pmp16`, and `scripts/setup_zephyr.sh`), then `scripts/run_all.sh` (about 35 minutes). The
README's "Reproduce" section has the individual commands.

### Commits

| Commit | What |
|---|---|
| `8a802c8` | FreeRTOS on the Ibex Simple System (`hello`) |
| `1d9fc13` | boot-time PMP lock and `apps/isolation` |
| `cae7587` | walkthrough of the platform files (`docs/ibex-simple-system.md`) |
| `382a0a6` | out-of-context synthesis, PMP area and Fmax |
| `049bccf` | PMP edge and sweep tests |
| `00d5c94` | low-memory ML-DSA verify and its host test |
| `388a233` | ML-DSA verification in the boot agent |
| `0634854` | review fixes |
| `b2060c7` | Ibex demo system and the full update cycle |
