# quasar-rtos

RTOS ports and tests on the QUASAR low-end core candidates (Ibex, HORNET, TinyRocket). The core- and
board-specific code is in `platforms/`. The test programs in `apps/` are the same on every platform, so
the cores can be compared.

## Status

| Platform | RTOS | App | Result |
|---|---|---|---|
| `ibex-simple-system` (Verilator, Ibex small and maxperf) | FreeRTOS V11.3.3 | `hello` | PASS, 6/6 checks, on both configs |
| `ibex-simple-system`, `PMP_LOCK=1` (Ibex maxperf-pmp) | FreeRTOS V11.3.3 | `hello` | PASS, 6/6 checks, behind locked PMP entries |
| `ibex-simple-system`, `PMP_LOCK=1` (Ibex maxperf-pmp) | FreeRTOS V11.3.3 | `isolation` | PASS, 14/14 checks: FreeRTOS cannot read or write the agent data, write the agent code or the anchor; edges and every word tested |
| `ibex-simple-system` (all configs) | boot agent | every app | ML-DSA-65 verify of the image before it runs; 5 kinds of tampered package rejected |
| `ibex-simple-system` (maxperf-pmp, small) | FreeRTOS V11.3.3 | `mldsa-verify` | PASS: low-memory verify = reference verify in result and cycles, 10.4 KB instead of 58.5 KB of stack |
| `ibex-demo-system` (Verilator, stock `demo` and patched `demo-pmp`) | FreeRTOS V11.3.3 | `hello` | PASS, 6/6 checks; behind locked PMP on `demo-pmp` |
| `ibex-demo-system`, `PMP_LOCK=1` (`demo-pmp`) | FreeRTOS V11.3.3 | `isolation` | PASS, 14/14 checks |
| `ibex-demo-system`, `PMP_LOCK=1` (`demo-pmp`) | FreeRTOS V11.3.3 | `ota-update` | a full over-the-air update: received over the UART, staged, reset, checked, installed; tampered and rollback updates rejected, old version keeps running; a compromised app cannot force a rollback |
| `ibex-demo-system`, `PMP_LOCK=1` (`demo-pmp`) | FreeRTOS V11.3.3 | `mldsa-verify` | PASS for ML-DSA-44, -65 and -87, reference and low-memory |
| `ibex-demo-system` (`demo`, `demo-pmp`, `demo-pmp8`, `demo-pmp16`) | Zephyr v4.5.0 | `zephyr/apps/` | `hello` 6/6; `usermode` 9/9 (PMP isolation of threads; with 4 regions only with power-of-two alignment); `mldsa-verify` PASS for all three parameter sets. No update agent yet |

FreeRTOS context switches (`hello`, one round trip between two tasks through direct-to-task notifications,
which is 2 context switches):

| Ibex config | Cycles | Instructions |
|---|---|---|
| small | 1,086 | 635 |
| maxperf | 782 | 634 |
| demo system (behaves like small) | 1,086 | 635 |

Locked PMP costs no cycles: on maxperf-pmp, `hello`'s round trip is 782 cycles with and without the lock,
and both runs take 6,063,581 cycles in total, the same as maxperf without PMP; on the demo system 1,086 cycles
with and without. (Earlier versions measured 1,085–1,088 and 781–784: the code layout changed, not the work
done.)

The simulator always exits with status 0 (`simulator rc 0` in the logs), also when a test fails or the agent
rejects the package: scripts must look for `result PASS`, `exit <code>` or `agent REJECT` in the log.

Data: `results/freertos_ibex.csv`. Program output: `results/logs/`.

### Cost of PMP in hardware (Ibex maxperf, core alone)

`scripts/synth_ibex.sh`: `ibex_top` out of context (wrapper `synth/ibex_ooc_top.sv`, flow `synth/ibex_ooc.tcl`),
XC7A100T-2 (`xc7a100tftg256-2`, the CW305-A100 part), 5 ns clock, Vivado 2026.1, post-route. Fmax = 1000 / (5 ns − WNS).
This is the same method as the T1.5 core evaluation.

| PMP regions | LUT | FF | DSP | Fmax | Δ LUT | Δ Fmax |
|---:|---:|---:|---:|---:|---:|---:|
| none (`maxperf`) | 3,552 | 2,030 | 4 | 85.4 MHz | – | – |
| 4 | 4,971 | 2,182 | 4 | 84.6 MHz | +1,419 (+40 %) | −0.9 % |
| 8 | 6,458 | 2,334 | 4 | 81.6 MHz | +2,906 (+82 %) | −4.4 % |
| 16 (`maxperf-pmp`) | 9,254 | 2,636 | 4 | 74.7 MHz | +5,702 (+161 %) | −12.5 % |

- About 355 LUT and 38 FF per region. Ibex checks every region on three channels at once (two instruction
  fetches, one data access), and each check compares a 32-bit address.
- From 8 regions up, the critical path ends in the PMP check of the load/store unit (`pmp_err_q`). Below that it
  is the core's usual path.
- The boot-time lock uses 3 entries, so 4 regions are enough: +1.4k LUT and no real Fmax cost.
- This `maxperf` has 3,552 LUT, while the T1.5 workbook (colleague's run) has 2,914 at a similar Fmax (84.1 MHz).
  The wrapper here keeps all interrupts and the debug request as ports. Compare the rows with each other, not
  with the workbook.
- Data: `results/ibex_pmp_area.csv`, Vivado reports in `results/synth/`. The demo system's Ibex configuration
  (0/4/8/16 regions: +1,571 LUT for 4, Fmax 74.3–74.8 MHz, limited by its performance counters):
  `results/ibex_pmp_area_demo.csv`. Power (`power_route.rpt`) is vectorless,
  at the 200 MHz constraint.

Area per RTOS setup, per module and for the whole demo system: [docs/rtos-area.md](docs/rtos-area.md).
FreeRTOS against Zephyr, area and ML-DSA verify: [docs/freertos-vs-zephyr.md](docs/freertos-vs-zephyr.md).

### Secure boot: ML-DSA verify in the boot agent (T1.2 AUTH-01..05, PERF-01, PERF-02)

Every build now boots through an update agent before any application code runs:

```
reset (0x100080) ─ j agent_reset ─► agent (lib/boot-agent; own stack in the agent data region)
    0. a staged update (demo system): the same checks on it, install only if all pass (see below)
    1. anchor and manifest sane          (magic, format, ML-DSA parameter set, image address and size)
    2. SHAKE256(public key) = anchor key hash                    REQ-OTA-KEY-02
    3. manifest security version >= anchor minimum               rollback
    4. SHAKE256-512(image in RAM) = manifest digest              AUTH-02/03/05
    5. ML-DSA verify(manifest, context "QUASAR-OTA-manifest-v1")  AUTH-01/02
    any failure: "agent REJECT <reason>", stop (a device would go to recovery)
    6. wipe the agent stack, lock PMP (PMP_LOCK=1)               AUTH-04
    7. jump to reset_handler ─► FreeRTOS application
```

- The reset vector's jump is the only application instruction that runs before verification. On a board the
  boot address would be the agent's own ROM.
- The signed message is a manifest (`lib/ota/ota_format.h`): load address, size and SHAKE256-512 digest of
  the image, a security version. The image is code, constants and the initial values of `.data`; startup copies
  `.data` to the data region, so the application never writes to the signed bytes and the image still verifies
  after a warm reset (the first version ran `.data` in place, and the update test caught it). `tools/ota-sign` signs the linked image after linking and writes the package
  (manifest, public key, signature) and the trust anchor (public-key hash, minimum version) into the ELF.
- The signing key is derived from a fixed seed: a demo key, not a secret.
- The verifier is `lib/mldsa-lowmem`: the reference verification computed one row of the matrix at a time.
  The reference keeps A, z, t1, w1 and h at once (about 57 KB for ML-DSA-65); row by row, only ẑ, ĉ, two
  temporaries and one SHAKE state are live. It uses the reference library's own functions and gives
  bit-identical results: `lib/mldsa-lowmem/test` checks it against the reference on the host, 1,000 key pairs
  per parameter set, about 27,000 valid and corrupted inputs each, 0 mismatches.
- The agent is self-contained: the build fails if any agent object references code outside the agent
  (`mk/boot-agent.mk`, after linking). It prints its own lines (`agent …`) through the platform's
  `agent_console.c`, without libc. The same agent (`lib/boot-agent`) runs on both platforms; a platform
  provides only its memory map (`link.ld`) and that console.

**Results** (Verilator, `hello`, image 18,656 bytes; `results/ota_boot.csv`):

| Core | ML-DSA | Key hash | Image digest | ML-DSA verify | Total | Agent stack peak | Package |
|---|---|---:|---:|---:|---:|---:|---:|
| maxperf-pmp, PMP locked | 44 | 0.23 M | 3.23 M | 3.56 M | 7.02 M | 9,412 B | 3,820 B |
| maxperf-pmp, PMP locked | **65** | 0.35 M | 3.23 M | **5.97 M** | 9.55 M | **10,388 B** | 5,352 B |
| maxperf-pmp, PMP locked | 87 | 0.47 M | 3.23 M | 10.15 M | 13.84 M | 12,452 B | 7,308 B |
| maxperf (no PMP) | 65 | 0.35 M | 3.23 M | 5.97 M | 9.55 M | 10,388 B | 5,352 B |
| small (no PMP) | 65 | 0.47 M | 4.35 M | 7.84 M | 12.66 M | 10,388 B | 5,352 B |
| demo system, PMP locked (`demo-pmp`) | 65 | 0.47 M | 4.35 M | 7.84 M | 12.66 M | 10,388 B | 5,352 B |

Cycles in millions. Agent code and constants: 15.8–16.1 KB.

- **PERF-02 (verify < 150 ms).** ML-DSA-65 on maxperf: 119 ms at 50 MHz, 71 ms at 84.6 MHz (Fmax with 4 PMP
  regions). The minimum clock for 150 ms is 39.8 MHz on maxperf and 52.3 MHz on small and on the demo
  system's Ibex (157 ms at its 50 MHz, so it misses the target slightly). ML-DSA-87 needs 67.6 MHz on
  maxperf, ML-DSA-44 23.7 MHz.
- **PERF-01 (whole update process < 50 kB RAM).** Agent stack 10.4 KB plus the package 5.4 KB: 15.7 KB for
  ML-DSA-65, 19.8 KB for ML-DSA-87. With the reference verify (58.5 KB of stack) the limit would be broken.
- **Image hashing will dominate.** SHAKE256 in C costs 173 cycles per byte on maxperf (233 on small). This
  image is 18.7 KB; a 256 KiB image would take 45 M cycles, about 0.9 s at 50 MHz, eight times the
  signature check. A Keccak accelerator (HORCRUX has one) or hashing while receiving would help.
- PMP costs no cycles: maxperf and maxperf-pmp give identical numbers.

**Reference against low-memory verify** (`apps/mldsa-verify`, same package, each verify in its own task,
peak stack from FreeRTOS's stack watermark; `results/mldsa_verify_ref_vs_lowmem.csv`):

| Core | Verify | Cycles | Peak stack | Valid / tampered signature |
|---|---|---:|---:|---|
| maxperf-pmp | reference (pq-crystals) | 5,993,981 | 58,492 B | accepted / rejected |
| maxperf-pmp | low-memory | 5,992,653 | 10,364 B | accepted / rejected |
| small | reference | 7,879,495 | 58,492 B | accepted / rejected |
| small | low-memory | 7,877,997 | 10,364 B | accepted / rejected |

**Tampered packages** (`OTA_TAMPER=…`, maxperf-pmp, PMP locked): all rejected, and the application never
starts.

| Tamper | Agent output |
|---|---|
| `image` (one image byte changed after signing) | `REJECT image digest does not match the manifest` |
| `signature` (one bit flipped) | `REJECT ML-DSA signature` |
| `manifest` (security version changed after signing) | `REJECT ML-DSA signature` |
| `key` (signed with another key, its public key in the package) | `REJECT public key does not match the anchor` |
| `rollback` (correctly signed, version below the anchor minimum) | `REJECT security version too low` |

Not done yet:
- Fault-attack hardening of the decisions (REQ-OTA-PHY-01).
- A persistent version counter. The anchor's minimum stands in for it: the agent raises it to every version
  it boots, and only the agent can write it (PMP read-only afterwards). It lives in RAM, so it lasts until
  power-off; on a device it would be a monotonic counter in OTP or flash.
- Decryption (CONF-01, a MAY).
- A/B slots and recovery: a rejected update keeps the old image, but there is no second slot to fall back to
  if the active image itself is damaged.
- The agent code region on the demo system (16 KiB) has about 300 bytes left: fault hardening will need a
  larger region there.
- Receiving an image on the Simple System (the package is linked into the ELF there). The demo system does receive
  updates, see below.

### Ibex demo system and a full over-the-air update (Verilator)

`platforms/ibex-demo-system` runs the same agent and apps on the Ibex demo system
(`third_party/ibex-demo-system`, the SoC that runs on the 7-series boards): 128 KiB RAM, UART, timer, 50 MHz.
Its Ibex behaves like `small` (same cycles). Memory map:

```
0x100000  24 KiB  signed image          0x114000  16 KiB  agent code   (PMP R X)
0x106000  24 KiB  .data, .bss, heaps    0x118000  16 KiB  agent data   (PMP ---)
0x10C000  32 KiB  staging               0x11C000   8 KiB  package
                                        0x11E000   1 KiB  anchor       (PMP R)
                                        0x11F000   4 KiB  main / interrupt stack
```

The stock demo system has no PMP, and software cannot reset its core (only the JTAG debug module can). An
installed update needs both: the lock, and a reset back into the agent (a locked PMP clears only on reset).
`hw/ibex-demo-system/0001-pmp-and-software-reset.patch` adds them: PMP with 4 regions, and a reset controller at
0x80005000 that resets the core when the key 0x5A5A0001 is written, keeping RAM and peripherals. The patch is
applied to a copy (`scripts/build_sim.sh demo-pmp`); the submodule stays unchanged. **A QUASAR SoC with a
locked boot agent needs such a software-triggered reset (or a watchdog).** The patch also doubles the RAM to
256 KiB (64 of the XC7A100T's 135 block RAMs; it would not fit on an A35T), for the variant below.

**Reference ML-DSA verify in the update agent (`MLDSA_VERIFY=ref`, demo system only).** The pq-crystals
reference verify (`lib/boot-agent/agent_mldsa_ref.c`, the reference code unchanged) instead of the low-memory one.
It needs about 58 KB of stack, so `platforms/ibex-demo-system/link-mldsa-ref.ld` gives the update agent 32 KiB
for code and 128 KiB for data (up to the end of RAM, 0x140000) in the 256 KiB of the patched system (same layout as above up to 0x114000, then
package 0x114000, anchor 0x116000, stack 0x117000, agent code 0x118000, agent data 0x120000). Built and run as
`scripts/build.sh ibex-demo-system hello PMP_LOCK=1 MLDSA_VERIFY=ref` and
`PMP_LOCK=1 MLDSA_VERIFY=ref scripts/run_sim.sh hello demo-pmp`. Results (`results/ota_boot.csv`, verify `ref`):
ML-DSA-65 verify 7.85 M cycles, update agent stack 58.7 KB (+ 5.4 KB package: above the 50 kB of PERF-01);
ML-DSA-44 4.66 M cycles, 37.2 KB of stack; ML-DSA-87 13.36 M cycles, 93.6 KB of stack. Isolation 14/14 (the edge
test leaves out accesses above the end of RAM, `_ram_end`) and all five tamper modes as with the low-memory verify.

The update cycle (`apps/ota-update`, `scripts/run_ota.sh`, host side `tools/ota-send/send_update.py`):

1. Version 1 boots (agent verifies it, PMP locked) and prints `ota ready`.
2. The host writes the update into the simulated UART (uartdpi pseudo-terminal): header (magic, sizes, CRC32),
   package, image. The app stores it in the staging region, checks the CRC, marks it pending and resets the
   core through the reset controller.
3. The agent finds the pending update and checks the staged copy: key, version (not below the anchor's
   minimum or the running image's), digest, signature. Only if all pass does it copy image and package over the active
   ones (REQ-OTA-AUTH-05); otherwise it marks the update rejected and changes nothing. Then it verifies the
   active image as on every boot, locks PMP and starts it.
4. The app reports what happened.

Results (`results/ota_cycles.csv`, image 13,024 bytes, package 5,352 bytes):

| Running | Update | Receive (UART, 115,200 baud) | Staged check | Outcome |
|---|---|---:|---:|---|
| v1 | v2 | 81.4 M cycles (1.6 s at 50 MHz) | 11.3 M cycles | installed (copy 0.17 M cycles), anchor minimum raised to 2; v2 runs, built as v2 |
| v1 | v2, signature bit flipped | 81.3 M | 11.3 M | rejected: ML-DSA signature; v1 keeps running |
| v1 | v2, image byte changed | 81.4 M | 3.5 M | rejected: image digest; v1 keeps running |
| v3 | v2, correctly signed | 81.3 M | 0.5 M | rejected: security version too low; v3 keeps running |
| v3, compromised app | v2, correctly signed | 81.3 M | 0.5 M | rejected: security version too low; the device stops |

The receive time varies by about 0.06 % between runs: it depends on when the host writes into the simulated
UART.

**Rollback by a compromised application.** The active slot is unprotected RAM, so code running in the application can
change it. It could lower the version in the active manifest and then stage an older, validly signed update, or write
an older signed image and package directly into the active slot. To stop both, the agent raises the anchor's minimum
version to the version it is about to start, on **every** accepted boot (`agent anchor minimum version raised to 3` in
the log). The anchor is read-only for everyone else once PMP is locked.

The last row tests the first attack (`OTA_ATTACK=1`): the v3 app sets its own version to 0 and stages v2. The agent
refuses v2. It then also refuses the changed v3 manifest and stops, because there is no second slot to recover from:
such an application can disable the device, but not downgrade it. Until 2026-12-17 the agent raised the minimum only
after an install, and this attack worked on a device that had never been updated.

The minimum lives in RAM and lasts until power-off; on a device it would be a monotonic counter in OTP or flash.

### Boot-time isolation (T1.2 REQ-OTA-AUTH-04)

With `PMP_LOCK=1` the agent locks three PMP entries before it starts the application, so 4 PMP regions are
enough:

| Entry | Region | Size | Permissions after boot |
|---|---|---|---|
| 0 | trust anchor, 0x1E7000 | 4 KiB | locked, read-only |
| 1 | agent code and constants, 0x1E8000 | 32 KiB | locked, read and execute (immutable, like a boot ROM) |
| 2 | agent data, device secret and agent stack, 0x1F0000 | 32 KiB | locked, no access |

Locked entries apply to M-mode too and only a reset clears them. FreeRTOS and every task still run in M-mode,
unchanged.

The agent code has to stay executable. The lock is the agent's last instruction, and Ibex checks the next
fetch against the new configuration. Leaving it callable gives the application nothing: everything runs in
M-mode anyway, the code needs no writable state, and the secrets stay locked. `apps/mldsa-verify` uses this
to call the agent's verifier.

`apps/isolation`, run from FreeRTOS tasks:

| Check | Locked (maxperf-pmp, `PMP_LOCK=1`) | Not locked (same app, no `PMP_LOCK`) |
|---|---|---|
| read anchor | ok, no fault | ok |
| write anchor | store access fault (mcause 7), value unchanged | written (version 1 → 99) |
| read secret | load access fault (mcause 5), nothing loaded | secret word read |
| jump into the agent data region | instruction access fault (mcause 1) | – (not run: it would execute data) |
| write secret | store access fault (mcause 7) | written |
| clear pmpcfg0 / pmpaddr0-2, set mseccfg.RLB | ignored, secret still faults | – |
| second task, priority 1 | load access fault | secret word read |
| edges, each region: byte, halfword and word loads and stores at the first and last bytes inside and the bytes just outside, plus a misaligned word across each edge (28 accesses per region) | all as expected: inside refused unless allowed (anchor and agent-code reads), outside allowed | the accesses inside are allowed |
| sweep: a word load and a word store at every word (anchor 1,024 words, agent code 8,192, agent data 8,192) | every store refused, every agent-data load refused, anchor and agent-code loads allowed | nothing refused |

A refused access passes only with the right `mcause` (5 load, 7 store, 1 fetch), `mtval` on the accessed
bytes (exactly the address for an aligned access), and for a load the destination register unchanged. The
expectations come from the platform's description of the regions (`platform_isolation_regions`). A refused
access costs about 300 cycles (trap, FreeRTOS context save and restore, handler).

**Misaligned stores across an edge.** Ibex does a misaligned word as two aligned bus accesses. When a store
straddles the edge of a region it may not write, the store faults and the protected half is not written, but
the half outside the region **is** written, whichever of the two halves is protected
(`info misaligned store …` lines in the log). The RISC-V privileged spec allows such partial writes. Nothing
leaks into or out of the protected region, but a faulting store is not free of side effects: a fault handler
must not assume memory next to a protected region is unchanged.

What this covers and what it does not:
- It covers memory: after boot no software can read or write the agent's data and secret, change the agent
  code or change the anchor.
- The agent's checks run only at boot. An update is stored, the device resets, and the agent verifies it.
- M-mode FreeRTOS can still change `mtvec`, mask interrupts or use the free PMP entries. Isolating the tasks
  from each other would need U-mode tasks (Zephyr, or a FreeRTOS port we would write ourselves).
- The test code skips a faulting access instead of stopping (`platform_fault_expect`), which is only for the
  test. In a product, an access fault would be a fault response (REQ-OTA-PHY-05).

## Layout

| Path | |
|---|---|
| `third_party/FreeRTOS-Kernel` | submodule, FreeRTOS/FreeRTOS-Kernel at V11.3.3. Used unchanged. |
| `third_party/ibex` | submodule, lowRISC/ibex at c06c5bde (same commit as horcrux-core-evaluation). Used unchanged. |
| `third_party/dilithium` | submodule, pq-crystals/dilithium at d35ba3f (same commit as ibex-pqc), FIPS 204 ML-DSA reference. Used unchanged. |
| `third_party/ibex-demo-system` | submodule, lowRISC/ibex-demo-system at d37beb7 (same commit as ibex-pqc). Used unchanged; `hw/` patches a copy. |
| `hw/ibex-demo-system/` | RTL patch for the demo system: PMP and a software core reset (`scripts/build_sim.sh demo-pmp`) |
| `lib/boot-agent/` | the boot agent, shared by the platforms (`agent_start.S`, `agent.c`, `agent_regions.c`) |
| `lib/boot-isolation/` | application side of the lock (`isolation.c`: lock check, region list) |
| `lib/mldsa-lowmem/` | low-memory ML-DSA verify, and its host test against the reference (`test/`, `make`) |
| `lib/ota/` | trust anchor, update package, staging and UART stream formats (`ota_format.h`) |
| `tools/ota-sign/` | host tool: signs the application image, writes the package and the anchor |
| `tools/ota-send/` | host tool: sends an update into the simulated UART |
| `platforms/<name>/` | everything for one core or board: `FreeRTOSConfig.h`, the FreeRTOS RISC-V chip extensions header, startup code and vector table, linker script, console and exit (`platform.c`, `platform.h`), compiler flags (`platform.mk`) |
| `apps/<name>/` | test programs, platform independent (they only use `platform.h` and the FreeRTOS API) |
| `mk/app.mk` | builds one app for one platform: the app's sources, the platform's sources and the FreeRTOS kernel |
| `mk/boot-agent.mk` | boot agent build rules shared by the platforms: sources, flags, variants, self-containment check, signing |
| `scripts/` | `build_sim.sh`, `build.sh`, `run_sim.sh`, `run_ota.sh`, `run_all.sh` (rebuilds and reruns everything in `results/logs`, then `collect_results.py` writes the CSVs), `synth_ibex.sh`, `env.sh` |
| `synth/` | out-of-context Vivado flow for the Ibex core (`ibex_ooc_top.sv`, `ibex_ooc.tcl`) |
| `results/` | results and logs |
| `build/` | generated (gitignored); set `OUT=` in `local.env` to put it on another disk |

### `ibex-simple-system`

A walkthrough of every file in this platform and how they work with FreeRTOS: [`docs/ibex-simple-system.md`](docs/ibex-simple-system.md).

Ibex's Simple System has 1 MiB of RAM at 0x100000, a console register (SIM_CTRL, 0x20000), and an
mtime/mtimecmp timer at 0x30000 that counts one per clock cycle. FreeRTOS's own RISC-V port
(`portable/GCC/RISC-V`) is used with:

- `configMTIME_BASE_ADDRESS` = 0x30000 and `configMTIMECMP_BASE_ADDRESS` = 0x30008. The tick is 1 kHz at a
  nominal 50 MHz, so one tick is 50,000 cycles.
- A vector table for Ibex's vectored trap mode (`startup.S`):
  - exceptions → `freertos_risc_v_exception_handler` (ecall = yield);
  - the timer → `freertos_risc_v_mtimer_interrupt_handler`;
  - anything else → an error message and the end of the simulation.
- A chip extensions header: mtime is present, there is no SiFive CLINT, and there are no extra registers to
  save.
- Interrupts use the stack that `main()` ran on (`__freertos_irq_stack_top`). Task stacks come from
  `heap_4` (64 KiB).
- Software built for rv32imc (Ibex's `small` and `maxperf` configs both run it) with the RV32 GCC and
  newlib-nano.
- The boot agent before the application (`lib/boot-agent`, see above). With `PMP_LOCK=1` it uses the PMP
  CSRs, so that build needs an Ibex with PMP (`maxperf-pmp`); on `small` or `maxperf` those CSRs are illegal
  instructions.
- Linker regions: signed image 0x100000 (512 KiB), data 0x180000 (400 KiB: `.data`, `.bss`, heaps), package
  0x1E4000 (12 KiB), anchor 0x1E7000 (4 KiB), agent code 0x1E8000 (32 KiB), agent data 0x1F0000 (32 KiB),
  stack 0x1F8000 (32 KiB). No staging region and no reset controller, so no receive path here.
- Build variables (`scripts/build.sh … VAR=value`, the same for `scripts/run_sim.sh` as environment
  variables): `PMP_LOCK=1`, `DILITHIUM_MODE=2|3|5` (ML-DSA-44/65/87, default 3), `OTA_TAMPER=none|image|
  signature|manifest|key|rollback`, `OTA_SVN`, `OTA_MIN_SVN`. Each combination builds into its own directory.
  The same for `ibex-demo-system`.

### `hello`

A port check. One controller task runs these tests:

| Check | What it tests |
|---|---|
| tick | `xTaskDelayUntil` over 50 ticks: the tick count and `mcycle` agree with the tick rate |
| queue | producer and consumer tasks, 20 values through a queue, complete and in order |
| timer | a one-shot software timer fires after its period |
| preempt | a higher-priority task woken by a notification runs before the sender continues |
| slice | two busy tasks of equal priority both run (time slicing on the tick interrupt) |
| mutex | two tasks increment a shared counter under a mutex, with forced yields inside, and no update is lost |

It also prints the notification round-trip cycles, the free heap and the stack high-water mark, then
`result PASS|FAIL`.

## Reproduce

Requirements: Verilator 5, FuseSoC, and an RV32 GCC with newlib and an `rv32imc`/`ilp32` multilib. Set its
prefix in `local.env`, e.g. `RV32=/opt/riscv32/bin/riscv32-unknown-elf-`.

```sh
git submodule update --init third_party/FreeRTOS-Kernel third_party/ibex third_party/dilithium third_party/ibex-demo-system
scripts/build_sim.sh small                      # or maxperf; a few minutes
scripts/build.sh ibex-simple-system hello
scripts/run_sim.sh hello small                  # log: build/run/ibex-small_hello.log, about 12 s

# PMP area and Fmax (Vivado on PATH; about 6 min per configuration)
scripts/synth_ibex.sh maxperf
SET="PMPNumRegions=4" scripts/synth_ibex.sh maxperf-pmp

# locked PMP
scripts/build_sim.sh maxperf-pmp
scripts/build.sh ibex-simple-system isolation PMP_LOCK=1
PMP_LOCK=1 scripts/run_sim.sh isolation maxperf-pmp   # log: build/run/ibex-maxperf-pmp_isolation_pmplock.log

# ML-DSA: host check of the low-memory verify, then reference against low-memory on Ibex
make -C lib/mldsa-lowmem/test                    # ITERS=1000 for 1,000 key pairs per parameter set
scripts/build.sh ibex-simple-system mldsa-verify PMP_LOCK=1
PMP_LOCK=1 scripts/run_sim.sh mldsa-verify maxperf-pmp

# a tampered package must be rejected
scripts/build.sh ibex-simple-system hello PMP_LOCK=1 OTA_TAMPER=signature
PMP_LOCK=1 OTA_TAMPER=signature scripts/run_sim.sh hello maxperf-pmp

# demo system: models (the first creates build/venv_demo with lowRISC's FuseSoC fork), then an update cycle
scripts/build_sim.sh demo
scripts/build_sim.sh demo-pmp                    # with hw/ibex-demo-system/*.patch
scripts/build.sh ibex-demo-system ota-update PMP_LOCK=1
scripts/build.sh ibex-demo-system ota-update PMP_LOCK=1 OTA_SVN=2
scripts/run_ota.sh                               # about 3 min; log: build/run/ota-cycle_v1-to-v2_none.log

# every log in results/logs and the CSVs made from them again, FreeRTOS and Zephyr (about 35 min; not the Vivado runs)
scripts/run_all.sh
```

## Adding things

- **A new app:** create `apps/<name>/` with its `.c` files. It builds for every platform. An optional
  `apps/<name>/app.mk` can set `APP_CFLAGS` (e.g. `-DconfigTOTAL_HEAP_SIZE=...`) and `APP_EXTRA_SRCS`.
  Don't name app files after agent sources: the linker places objects whose names match the agent patterns
  in the agent region.
- **A new core or board:** create `platforms/<name>/` with the same files as `ibex-demo-system` (including
  `agent_console.c` and a `link.ld` with the agent regions and object patterns), include `mk/boot-agent.mk`
  from its `platform.mk`, and add its simulator or board to `scripts/run_sim.sh`.
- **Zephyr:** runs on the Ibex demo system (kernel checks, user mode with PMP); see [zephyr/README.md](zephyr/README.md).
  A new app is a directory under `zephyr/apps/`, a new core needs its own SoC and board under `zephyr/`.
