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

## 2. Locked PMP on Ibex maxperf-pmp (2026-12-10): done

- Question: can FreeRTOS, unchanged and in M-mode, meet T1.2 AUTH-04 with the update agent in a boot stage
  behind locked PMP? Per-task U-mode isolation is not required by any WP1 document.
- Boot stage `agent.c`: agent stand-in (secret checked against a trust anchor), then with `PMP_LOCK=1` two
  locked NAPOT entries: anchor read-only, agent region no access.
- `apps/isolation`: 8/8 checks pass. Read, write and call of the agent region fault from any task; clearing
  the PMP CSRs from M-mode is ignored. The same app without the lock reads the secret and runs the agent.
- `hello` passes behind the lock. Round trip is 784 cycles without the lock and 781 with it, so PMP costs no
  cycles.
- Open: ask T1.2 whether boot-time isolation is enough.
- Added (2026-12-10): edge tests (byte/halfword/word at both edges of each region, misaligned words across
  the edges) and a sweep of every word of both regions: 12/12 pass with the lock, all new checks fail
  without it. Finding: a misaligned store across a protected edge faults but writes its unprotected half.

## 3. PMP area and Fmax (2026-12-10): done

- `scripts/synth_ibex.sh`: Ibex core alone, out of context, xc7a100tftg256-2, 5 ns, post-route (T1.5 method).
- maxperf 3,552 LUT / 85.4 MHz. With PMP: 4 regions +1,419 LUT / 84.6 MHz, 8 regions +2,906 / 81.6 MHz,
  16 regions +5,702 / 74.7 MHz. About 355 LUT per region; from 8 regions up the PMP check is the critical path.
- Conclusion: the boot-time lock needs 2 entries, so use PMPNumRegions=4. Zephyr user mode would need more.

## Next

- FreeRTOS on HORNET: `platforms/hornet-soc`. HORNET has its own timer and memory map, and builds with its
  `sw/common.mk` flags.
- FreeRTOS on TinyRocket (Chipyard, HTIF console, CLINT): `platforms/tinyrocket`.
- `apps/rtos-bench`: interrupt latency, context switch with a yield, and a semaphore ping-pong, to compare
  the cores.
- Zephyr: a west workspace on /mnt/depo, then Ibex. Check which Ibex boards Zephyr has (OpenTitan
  Earl Grey uses Ibex). The Simple System will probably need its own board and SoC definition.
- The Ibex demo system on FPGA (`platforms/ibex-demo-system`): UART and timer, same apps.
