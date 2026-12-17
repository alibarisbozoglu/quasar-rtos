# Zephyr on Ibex

Zephyr v4.5.0 on the stock Ibex demo system (RTL model, RV32IMC, 50 MHz, 128 KiB RAM). The kernel
passes the same six checks as `apps/hello` on FreeRTOS. User mode with PMP works on the patched system, also behind the locked
update agent. It has not run on an FPGA.

```sh
scripts/setup_zephyr.sh              # once: Zephyr and a Python venv, about 760 MB in $ZEPHYR_WS (local.env)
scripts/build_sim.sh demo            # once: the RTL model
scripts/build_zephyr.sh hello
scripts/run_sim.sh zephyr-hello demo # about 30 s; log in build/run/demo_zephyr-hello.log
```

## What is here

Zephyr supports Ibex only as part of OpenTitan Earl Grey, so the demo system needs its own SoC and board. This
repository is used as a Zephyr module (`module.yml`). Zephyr itself gets one small patch (`patches/`), which does nothing unless
`CONFIG_PMP_RESERVED_SLOTS` is set.

| Path | Content |
|---|---|
| `soc/lowrisc/ibex_demo_system` | SoC: vectored interrupts, no A extension, boot header (Ibex starts at RAM + 0x80) |
| `dts/riscv/lowrisc/ibex_demo_system.dtsi` | RAM, timer, UART, simulation control |
| `boards/lowrisc/ibex_demo_system` | board: console on the UART, code and data in RAM |
| `drivers/serial/uart_ibex_demo.c` | polled UART driver |
| `apps/hello` | the kernel checks |
| `apps/mldsa-verify` | reference ML-DSA verify in a kernel thread and in a user thread |
| `apps/usermode` | PMP isolation of user threads, and how many PMP entries it takes; with the update agent also its locked regions |
| `link-agent.ld`, `agent.overlay` | memory map for Zephyr behind the update agent (`scripts/build_zephyr_agent.sh`) |
| `patches/` | lets Zephyr leave the first PMP entries to the update agent |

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

| PMP entries | Settings | Result | Log (`results/logs/`) |
|---:|---|---|---|
| 16 | stack guards | 9/9 | `demo-pmp16_zephyr-usermode.log` |
| 8 | stack guards | 9/9, 6 entries used | `demo-pmp8_zephyr-usermode.log` |
| 4 | defaults | fails: no entry left for a partition | `demo-pmp_zephyr-usermode_default-align*.log` |
| 4 | `CONFIG_PMP_POWER_OF_TWO_ALIGNMENT=y` | 9/9, 3 entries used | `demo-pmp_zephyr-usermode_pow2.log` |

How PMP works and how many entries each setup needs: [docs/pmp.md](../docs/pmp.md).

## Behind the update agent

`scripts/build_zephyr_agent.sh` builds a Zephyr app as the image the update agent verifies. The agent (the same code as for
FreeRTOS, reference ML-DSA-44 verify) checks the signature, locks its three PMP entries and starts Zephyr.

```sh
scripts/setup_zephyr.sh              # applies zephyr/patches
VARIANT=8-agent scripts/build_zephyr_agent.sh usermode -DCONFIG_PMP_SLOTS=8 -DCONFIG_PMP_POWER_OF_TWO_ALIGNMENT=y
scripts/run_sim.sh zephyr-usermode-8-agent demo-pmp8
```

| PMP entries | App | Entries used | Result | Log (`results/logs/`) |
|---:|---|---:|---|---|
| 4 | `mldsa-verify`, kernel thread, Zephyr without PMP | 3 | pass | `demo-pmp_zephyr-mldsa-verify-44-agent.log` |
| 8 | `usermode`, aligned | 8 | 20/20 checks | `demo-pmp8_zephyr-usermode-agent.log` |
| 12 | `mldsa-verify`, user thread, not aligned | 11 | pass | `demo-pmp12_zephyr-mldsa-verify-44-agent-user.log` |

The 11 extra checks of `usermode` try to reach the agent's secret, code and trust anchor from a user thread and from the kernel, and to
switch the lock off. There is no staging region, so receiving an update works only with FreeRTOS.

## ML-DSA verify

The pq-crystals reference verify, with the GCC and flags of the FreeRTOS builds. ML-DSA-44 is the default;
`-DDILITHIUM_MODE=3` or `5` selects ML-DSA-65 or 87. Results and the comparison with FreeRTOS:
[docs/freertos-vs-zephyr.md](../docs/freertos-vs-zephyr.md).

```sh
VARIANT=44 scripts/build_zephyr.sh mldsa-verify                                      # kernel thread
VARIANT=44-user scripts/build_zephyr.sh mldsa-verify -DEXTRA_CONF_FILE=user.conf     # kernel and user thread
scripts/run_sim.sh zephyr-mldsa-verify-44 demo-pmp
scripts/run_sim.sh zephyr-mldsa-verify-44-user demo-pmp8
```
