# quasar-rtos

RTOS ports and tests on the QUASAR low-end core candidates (Ibex, HORNET, TinyRocket). The core- and
board-specific code is in `platforms/`. The test programs in `apps/` are the same on every platform, so
the cores can be compared.

## Status

| Platform | RTOS | App | Result |
|---|---|---|---|
| `ibex-simple-system` (Verilator, Ibex small and maxperf) | FreeRTOS V11.3.3 | `hello` | PASS, 6/6 checks, on both configs |
| `ibex-simple-system`, `PMP_LOCK=1` (Ibex maxperf-pmp) | FreeRTOS V11.3.3 | `hello` | PASS, 6/6 checks, behind locked PMP entries |
| `ibex-simple-system`, `PMP_LOCK=1` (Ibex maxperf-pmp) | FreeRTOS V11.3.3 | `isolation` | PASS, 15/15 checks: FreeRTOS cannot read or write the agent data, write the agent code or the anchor; edges and every word tested |
| `ibex-simple-system` (all configs) | boot agent | every app | ML-DSA-65 verify of the image before it runs; 5 kinds of tampered package rejected |
| `ibex-simple-system` (maxperf-pmp, small) | FreeRTOS V11.3.3 | `mldsa-verify` | PASS: low-memory verify = reference verify in result and cycles, 10.4 KB instead of 58.5 KB of stack |

FreeRTOS context switches (`hello`, one round trip between two tasks through direct-to-task notifications,
which is 2 context switches):

| Ibex config | Cycles | Instructions |
|---|---|---|
| small | 1,085 | 636 |
| maxperf | 781 | 636 |

Locked PMP costs no cycles: on maxperf-pmp, `hello`'s round trip is 781 cycles with and without the lock,
and both runs take 6,063,575 cycles in total, the same as maxperf without PMP. (Before the boot agent, the
numbers were 1,088 and 784: the code layout changed, not the work done.)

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
- The boot-time lock uses 2 entries, so 4 regions are enough: +1.4k LUT and no real Fmax cost.
- This `maxperf` has 3,552 LUT, while the T1.5 workbook (colleague's run) has 2,914 at a similar Fmax (84.1 MHz).
  The wrapper here keeps all interrupts and the debug request as ports. Compare the rows with each other, not
  with the workbook.
- Data: `results/ibex_pmp_area.csv`, Vivado reports in `results/synth/`. Power (`power_route.rpt`) is vectorless,
  at the 200 MHz constraint.

### Secure boot: ML-DSA verify in the boot agent (T1.2 AUTH-01..05, PERF-01, PERF-02)

Every build now boots through an update agent before any application code runs:

```
reset (0x100080) ─ j agent_reset ─► agent (agent_start.S, agent.c; own stack in the agent data region)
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
  the image, a security version. `tools/ota-sign` signs the linked image after linking and writes the package
  (manifest, public key, signature) and the trust anchor (public-key hash, minimum version) into the ELF.
- The signing key is derived from a fixed seed: a demo key, not a secret.
- The verifier is `lib/mldsa-lowmem`: the reference verification computed one row of the matrix at a time.
  The reference keeps A, z, t1, w1 and h at once (about 57 KB for ML-DSA-65); row by row, only ẑ, ĉ, two
  temporaries and one SHAKE state are live. It uses the reference library's own functions and gives
  bit-identical results: `lib/mldsa-lowmem/test` checks it against the reference on the host, 1,000 key pairs
  per parameter set, about 27,000 valid and corrupted inputs each, 0 mismatches.
- The agent is self-contained: the build fails if any agent object references code outside the agent
  (`platform.mk`, after linking). It prints its own lines (`agent …`) without libc.

**Results** (Verilator, image 18,768 bytes, `hello`; `results/ota_boot.csv`):

| Core | ML-DSA | Key hash | Image digest | ML-DSA verify | Total | Agent stack peak | Package |
|---|---|---:|---:|---:|---:|---:|---:|
| maxperf-pmp, PMP locked | 44 | 0.24 M | 3.26 M | 3.56 M | 7.06 M | 9,348 B | 3,820 B |
| maxperf-pmp, PMP locked | **65** | 0.35 M | 3.26 M | **5.98 M** | 9.60 M | **10,324 B** | 5,352 B |
| maxperf-pmp, PMP locked | 87 | 0.47 M | 3.25 M | 10.15 M | 13.87 M | 12,388 B | 7,308 B |
| maxperf (no PMP) | 65 | 0.35 M | 3.26 M | 5.98 M | 9.60 M | 10,324 B | 5,352 B |
| small (no PMP) | 65 | 0.47 M | 4.39 M | 7.85 M | 12.71 M | 10,324 B | 5,352 B |

Cycles in millions. Agent code and constants: 14.5 KB.

- **PERF-02 (verify < 150 ms).** ML-DSA-65 on maxperf: 120 ms at 50 MHz, 71 ms at 84.6 MHz (Fmax with 4 PMP
  regions). The minimum clock for 150 ms is 39.9 MHz on maxperf and 52.3 MHz on small (157 ms at 50 MHz, so
  small needs a little more than 50 MHz). ML-DSA-87 needs 67.6 MHz on maxperf, ML-DSA-44 23.7 MHz.
- **PERF-01 (whole update process < 50 kB RAM).** Agent stack 10.3 KB plus the package 5.4 KB: 15.7 KB for
  ML-DSA-65, 19.7 KB for ML-DSA-87. With the reference verify (58.5 KB of stack) the limit would be broken.
- **Image hashing will dominate.** SHAKE256 in C costs 174 cycles per byte on maxperf (234 on small). This
  image is 18.8 KB; a 256 KiB image would take 46 M cycles, about 0.9 s at 50 MHz, eight times the
  signature check. A Keccak accelerator (HORCRUX has one) or hashing while receiving would help.
- PMP costs no cycles: maxperf and maxperf-pmp give identical numbers.

**Reference against low-memory verify** (`apps/mldsa-verify`, same package, each verify in its own task,
peak stack from FreeRTOS's stack watermark; `results/mldsa_verify_ref_vs_lowmem.csv`):

| Core | Verify | Cycles | Peak stack | Valid / tampered signature |
|---|---|---:|---:|---|
| maxperf-pmp | reference (pq-crystals) | 6,002,078 | 58,492 B | accepted / rejected |
| maxperf-pmp | low-memory | 6,001,101 | 10,364 B | accepted / rejected |
| small | reference | 7,887,636 | 58,492 B | accepted / rejected |
| small | low-memory | 7,886,570 | 10,364 B | accepted / rejected |

**Tampered packages** (`OTA_TAMPER=…`, maxperf-pmp, PMP locked): all rejected, and the application never
starts.

| Tamper | Agent output |
|---|---|
| `image` (one image byte changed after signing) | `REJECT image digest does not match the manifest` |
| `signature` (one bit flipped) | `REJECT ML-DSA signature` |
| `manifest` (security version changed after signing) | `REJECT ML-DSA signature` |
| `key` (signed with another key, its public key in the package) | `REJECT public key does not match the anchor` |
| `rollback` (correctly signed, version below the anchor minimum) | `REJECT security version below the anchor minimum` |

Not done yet:
- Fault-attack hardening of the decisions (REQ-OTA-PHY-01).
- A persistent version counter: the anchor's minimum stands in for it.
- Decryption (CONF-01, a MAY).
- A/B slots and recovery.
- Receiving the image (the package is linked into the ELF here).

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
| `lib/mldsa-lowmem/` | low-memory ML-DSA verify, and its host test against the reference (`test/`, `make`) |
| `lib/ota/` | trust anchor and update package format (`ota_format.h`) |
| `tools/ota-sign/` | host tool: signs the application image, writes the package and the anchor |
| `platforms/<name>/` | everything for one core or board: `FreeRTOSConfig.h`, the FreeRTOS RISC-V chip extensions header, startup code and vector table, linker script, console and exit (`platform.c`, `platform.h`), compiler flags (`platform.mk`) |
| `apps/<name>/` | test programs, platform independent (they only use `platform.h` and the FreeRTOS API) |
| `mk/app.mk` | builds one app for one platform: the app's sources, the platform's sources and the FreeRTOS kernel |
| `scripts/` | `build_sim.sh`, `build.sh`, `run_sim.sh`, `synth_ibex.sh`, `env.sh` |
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
- A boot agent before the application (`agent_start.S`, `agent.c`, `agent_regions.c`, see above). With
  `PMP_LOCK=1` it uses the PMP CSRs, so that build needs an Ibex with PMP (`maxperf-pmp`); on `small` or
  `maxperf` those CSRs are illegal instructions.
- Linker regions: image and RAM 0x100000–0x1E3FFF, package 0x1E4000 (12 KiB), anchor 0x1E7000 (4 KiB), agent
  code 0x1E8000 (32 KiB), agent data 0x1F0000 (32 KiB), stack 0x1F8000 (32 KiB).
- Build variables (`scripts/build.sh … VAR=value`, the same for `scripts/run_sim.sh` as environment
  variables): `PMP_LOCK=1`, `DILITHIUM_MODE=2|3|5` (ML-DSA-44/65/87, default 3), `OTA_TAMPER=none|image|
  signature|manifest|key|rollback`, `OTA_SVN`, `OTA_MIN_SVN`. Each combination builds into its own directory.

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
git submodule update --init third_party/FreeRTOS-Kernel third_party/ibex third_party/dilithium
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
```

## Adding things

- **A new app:** create `apps/<name>/` with its `.c` files. It builds for every platform. An optional
  `apps/<name>/app.mk` can set `APP_CFLAGS` (e.g. `-DconfigTOTAL_HEAP_SIZE=...`) and `APP_EXTRA_SRCS`.
  Don't name app files after agent sources: the linker places objects whose names match the agent patterns
  in the agent region.
- **A new core or board:** create `platforms/<name>/` with the same files as `ibex-simple-system`, plus a run
  script for its simulator or board.
- **Zephyr:** planned as a west workspace under `third_party/`, using its own board files per platform. Its
  workspace is large, so it should live on another disk.
