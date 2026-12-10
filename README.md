# quasar-rtos

RTOS ports and tests on the QUASAR low-end core candidates (Ibex, HORNET, TinyRocket). The core- and
board-specific code is in `platforms/`. The test programs in `apps/` are the same on every platform, so
the cores can be compared.

## Status

| Platform | RTOS | App | Result |
|---|---|---|---|
| `ibex-simple-system` (Verilator, Ibex small and maxperf) | FreeRTOS V11.3.3 | `hello` | PASS, 6/6 checks, on both configs |
| `ibex-simple-system`, `PMP_LOCK=1` (Ibex maxperf-pmp) | FreeRTOS V11.3.3 | `hello` | PASS, 6/6 checks, behind locked PMP entries |
| `ibex-simple-system`, `PMP_LOCK=1` (Ibex maxperf-pmp) | FreeRTOS V11.3.3 | `isolation` | PASS, 12/12 checks: FreeRTOS cannot read, write or call the agent region; edges and every word tested |

FreeRTOS context switches (`hello`, one round trip between two tasks through direct-to-task notifications,
which is 2 context switches):

| Ibex config | Cycles | Instructions |
|---|---|---|
| small | 1,088 | 636 |
| maxperf | 784 | 636 |

Locked PMP costs no cycles: on maxperf-pmp, `hello`'s round trip is 784 cycles without the lock and 781
with it (the 3 cycles come from a different code layout), and both runs take 6,064,154 cycles in total.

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

### Boot-time isolation (T1.2 REQ-OTA-AUTH-04)

Before `main()`, a boot stage (`platforms/ibex-simple-system/agent.c`) stands in for the OTA update agent:
it checks a 32-byte device secret against a trust anchor. With `PMP_LOCK=1` it then locks two PMP entries:

| Entry | Region | Size | Permissions after boot |
|---|---|---|---|
| 0 | trust anchor, 0x1EF000 | 4 KiB | locked, read-only |
| 1 | agent code, data and secret, 0x1F0000 | 32 KiB | locked, no access |

Locked entries apply to M-mode too and only a reset clears them. FreeRTOS and every task still run in
M-mode, unchanged. `apps/isolation`, run from FreeRTOS tasks:

| Check | Locked (maxperf-pmp, `PMP_LOCK=1`) | Not locked (same app, no `PMP_LOCK`) |
|---|---|---|
| read anchor | ok, no fault | ok |
| write anchor | store access fault (mcause 7), value unchanged | written (version 1 → 99) |
| read secret | load access fault (mcause 5), nothing loaded | secret word read |
| call agent code | instruction access fault (mcause 1), agent does not run | agent runs |
| write secret | store access fault (mcause 7) | written |
| clear pmpcfg0 / pmpaddr0-1, set mseccfg.RLB | ignored, secret still faults | – |
| second task, priority 1 | load access fault | secret word read |
| edges, each region: byte, halfword and word loads and stores at the first and last bytes inside and the bytes just outside, plus a misaligned word across each edge (28 accesses per region) | all as expected: inside refused unless allowed (anchor reads), outside allowed | the accesses inside are allowed |
| sweep: a word load and a word store at every word (anchor 1,024 words, agent 8,192) | every store refused, every agent load refused, every anchor load allowed | nothing refused |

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
- It covers memory: after boot no software can read the secret, run the agent or change the anchor.
- The agent can no longer run once FreeRTOS runs. An update is stored, the device resets, and the boot stage
  verifies and installs it.
- M-mode FreeRTOS can still change `mtvec`, mask interrupts or use the other 14 PMP entries. Isolating the
  tasks from each other would need U-mode tasks (Zephyr, or a FreeRTOS port we would write ourselves).
- The test code skips a faulting access instead of stopping (`platform_fault_expect`), which is only for the
  test. In a product, an access fault would be a fault response (REQ-OTA-PHY-05).

## Layout

| Path | |
|---|---|
| `third_party/FreeRTOS-Kernel` | submodule, FreeRTOS/FreeRTOS-Kernel at V11.3.3. Used unchanged. |
| `third_party/ibex` | submodule, lowRISC/ibex at c06c5bde (same commit as horcrux-core-evaluation). Used unchanged. |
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
- A boot stage before `main()` (`agent.c`, see above). With `PMP_LOCK=1` it uses the PMP CSRs, so that build
  needs an Ibex with PMP (`maxperf-pmp`); on `small` or `maxperf` those CSRs are illegal instructions.
- Linker regions: RAM 0x100000–0x1EEFFF, anchor 0x1EF000 (4 KiB), agent 0x1F0000 (32 KiB), stack
  0x1F8000 (32 KiB).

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
git submodule update --init third_party/FreeRTOS-Kernel third_party/ibex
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
```

## Adding things

- **A new app:** create `apps/<name>/` with its `.c` files. It builds for every platform.
- **A new core or board:** create `platforms/<name>/` with the same files as `ibex-simple-system`, plus a run
  script for its simulator or board.
- **Zephyr:** planned as a west workspace under `third_party/`, using its own board files per platform. Its
  workspace is large, so it should live on another disk.
