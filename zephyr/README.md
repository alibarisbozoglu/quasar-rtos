# Zephyr on Ibex

Zephyr v4.5.0 on the stock Ibex demo system (RTL model, RV32IMC, 50 MHz, 128 KiB RAM). The kernel
passes the same six checks as `apps/hello` on FreeRTOS, and user mode with PMP works on the patched system. There is
no update agent yet, and it has not run on an FPGA.

```sh
scripts/setup_zephyr.sh              # once: Zephyr and a Python venv, about 760 MB in $ZEPHYR_WS (local.env)
scripts/build_sim.sh demo            # once: the RTL model
scripts/build_zephyr.sh hello
scripts/run_sim.sh zephyr-hello demo # about 30 s; log in build/run/demo_zephyr-hello.log
```

## What is here

Zephyr supports Ibex only as part of OpenTitan Earl Grey, so the demo system needs its own SoC and board. This
repository is used as a Zephyr module (`module.yml`); Zephyr itself is unchanged.

| Path | Content |
|---|---|
| `soc/lowrisc/ibex_demo_system` | SoC: vectored interrupts, no A extension, boot header (Ibex starts at RAM + 0x80) |
| `dts/riscv/lowrisc/ibex_demo_system.dtsi` | RAM, timer, UART, simulation control |
| `boards/lowrisc/ibex_demo_system` | board: console on the UART, code and data in RAM |
| `drivers/serial/uart_ibex_demo.c` | polled UART driver |
| `apps/hello` | the kernel checks |
| `apps/mldsa-verify` | ML-DSA verify (reference or low-memory) in a kernel thread and in a user thread |
| `apps/usermode` | PMP isolation of user threads, and how many PMP entries it takes |

The timer needs no new code: Zephyr's `riscv,machine-timer` driver works with it. The compiler is the same RV32
GCC as for FreeRTOS, at `-O2`; no west workspace, Zephyr SDK or other modules are used.

## Result (2026-12-16)

`results/logs/demo_zephyr-hello.log`: all six checks pass. The image uses 36,336 B of RAM (code, data and stacks),
with assertions and stack checks on.

| Semaphore round trip (2 context switches) | Cycles | Instructions |
|---|---|---|
| as tested: 1 ms time slices, assertions and stack sentinel on | 4,758 | 2,328 |
| assertions and stack sentinel off | 4,400 | 2,086 |
| also time slicing off (the `slice` check then fails, as it should) | 559 | 317 |

- Time slicing is most of the cost of a switch here. Without it a round trip takes 559 cycles.
- FreeRTOS takes 1,086 cycles for its round trip, but with task notifications instead of semaphores and other
  debug checks, so the two are not a like-for-like comparison.
- Zephyr's idle thread executes `wfi`, and Ibex stops its clock while asleep: in 50 idle ticks (2.5 M cycles) the
  core clock ran for 2,881 cycles. `mcycle` stops too, so measure time across sleeps with the timer, not `mcycle`.

`scripts/run_all.sh` does not rerun this test. The last two rows come from
`scripts/build_zephyr.sh hello -DCONFIG_ASSERT=n -DCONFIG_STACK_SENTINEL=n [-DCONFIG_TIMESLICING=n]`; delete
`build/zephyr-ibex-demo-system/hello` afterwards, because CMake remembers these options.

## User mode with PMP

```sh
scripts/build_sim.sh demo-pmp8        # once: the patched demo system with 8 PMP regions
scripts/build_zephyr.sh usermode -DCONFIG_PMP_SLOTS=8 -DCONFIG_HW_STACK_PROTECTION=y
scripts/run_sim.sh zephyr-usermode demo-pmp8
```

| Regions | Settings | Result | Log (`results/logs/`) |
|---:|---|---|---|
| 16 | stack guards | 9/9 | `demo-pmp16_zephyr-usermode.log` |
| 8 | stack guards | 9/9, 6 entries used | `demo-pmp8_zephyr-usermode.log` |
| 4 | defaults | fails: no entry left for a partition | `demo-pmp_zephyr-usermode_default-align*.log` |
| 4 | `CONFIG_PMP_POWER_OF_TWO_ALIGNMENT=y` | 9/9, 3 entries used | `demo-pmp_zephyr-usermode_pow2.log` |

What this means for area: [docs/rtos-area.md](../docs/rtos-area.md).

## ML-DSA verify

The pq-crystals reference verify, with the GCC and flags of the FreeRTOS builds, on the patched demo system (256 KiB
RAM). "User thread" runs it in U-mode, confined by PMP to its own stack and one partition (8 regions).

| | Update agent (bare metal, with FreeRTOS) | Zephyr kernel thread, no PMP | Zephyr kernel thread, PMP build | Zephyr user thread | Peak stack (user thread) |
|---|---:|---:|---:|---:|---:|
| ML-DSA-44 | 4,664,274 | 4,689,398 | 4,719,446 | 4,723,207 | 36,852 B |
| ML-DSA-65 | 7,849,679 | 7,822,718 | 7,870,265 | 7,874,619 | 58,388 B |
| ML-DSA-87 | 13,358,444 | 13,338,924 | 13,403,413 | 13,408,947 | 93,476 B |

- Cycles. The valid signature is accepted and one with a flipped bit is rejected in every case.
- All within 1.3 % of the update agent. The user thread costs 3.8-5.5 k cycles more than a kernel thread in the same build
  (under 0.1 %). Zephyr's counts include starting the thread and waiting for its end.
- The package is signed over another image than the agent's, so small differences to the agent are expected.
- With `-DMLDSA_VERIFY=lowmem` (the update agent's verify) the cycles are the same within 1 % and the peak stack is
  9,284 / 10,260 / 12,324 B. It also runs in a user thread with 4 regions. Numbers:
  [docs/freertos-vs-zephyr.md](../docs/freertos-vs-zephyr.md).
- This is the verify only: no image hash, key hash, rollback check or locked anchor, which the update agent has.

```sh
VARIANT=65 scripts/build_zephyr.sh mldsa-verify -DDILITHIUM_MODE=3                                  # kernel thread
VARIANT=65-user scripts/build_zephyr.sh mldsa-verify -DDILITHIUM_MODE=3 -DEXTRA_CONF_FILE=user.conf # both
scripts/run_sim.sh zephyr-mldsa-verify-65 demo-pmp
scripts/run_sim.sh zephyr-mldsa-verify-65-user demo-pmp8
```
