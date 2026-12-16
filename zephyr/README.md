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
