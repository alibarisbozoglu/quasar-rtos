# Plan: RTOS on the QUASAR low-end cores

Goal (T1.5, ITU part of the low-end / high-end split): on the low-end candidates Ibex, HORNET and TinyRocket,
1. Zephyr and FreeRTOS ports,
2. OTA updates,
3. user mode and embedded TLS tests with Zephyr,
4. feasibility of side-channel analysis.

## Structure (agreed 2026-12-08)

- One repo, `~/gstl/quasar-rtos`.
- Core and board code goes in `platforms/`, test programs in `apps/`, shared by all platforms.
- Upstream code goes in `third_party/` as pinned submodules and is used unchanged.
- Large builds (Zephyr, Chipyard) go to /mnt/depo via `OUT=`.
- Do not push anything. Commit only when asked.

## 1. FreeRTOS on Ibex, Verilator (2026-12-08): done

- FreeRTOS-Kernel V11.3.3 and Ibex c06c5bde as submodules.
- `platforms/ibex-simple-system`:
  - the stock RISC-V port with the Simple System timer (mtime 0x30000, mtimecmp 0x30008);
  - a vector table that jumps to the port's vectored entry points;
  - a chip extensions header (mtime present, no CLINT, no extra registers);
  - a linker script, console and exit through SIM_CTRL, and FreeRTOS hooks.
- `apps/hello`: tick, queue, timer, preempt, slice and mutex checks, plus the notification round-trip
  cycles.
- Results: PASS on Ibex small and maxperf. Round trip is 1,088 cycles (small) and 784 cycles (maxperf), 636
  instructions. Each run takes about 12 s.

## Next

- FreeRTOS on HORNET: `platforms/hornet-soc`. HORNET has its own timer and memory map, and builds with its
  `sw/common.mk` flags.
- FreeRTOS on TinyRocket (Chipyard, HTIF console, CLINT): `platforms/tinyrocket`.
- `apps/rtos-bench`: interrupt latency, context switch with a yield, and a semaphore ping-pong, to compare
  the cores.
- Zephyr: a west workspace on /mnt/depo, then Ibex. Check which Ibex boards Zephyr has (OpenTitan
  Earl Grey uses Ibex). The Simple System will probably need its own board and SoC definition.
- The Ibex demo system on FPGA (`platforms/ibex-demo-system`): UART and timer, same apps.
