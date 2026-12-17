# Area of Ibex by number of PMP entries

An RTOS is software and adds no logic. The area differs only through the number of PMP entries (hardware slots, see [pmp.md](pmp.md))
the setup needs. Totals, clock speeds and the comparison of the RTOSes on the A100T and K160T:
[freertos-vs-zephyr.md](freertos-vs-zephyr.md). This page has the breakdown per module, for the XC7A100T-2 (Vivado 2026.1, out of
context, after place and route).

## Core by module (LUT)

Synthesis that keeps the module boundaries (`HIER=1`); totals are 1-7 % higher than in the comparison.

| Module | 0 | 4 | 8 | 12 | 16 entries |
|---|---:|---:|---:|---:|---:|
| PMP checker | 0 | 1,290 | 2,723 | 3,964 | 5,284 |
| CSRs, with PMP registers | 1,214 | 1,564 | 1,394 | 1,479 | 1,884 |
| ALU, multiplier/divider | 886 | 886 | 886 | 885 | 886 |
| decode, controller | 459 | 461 | 461 | 458 | 433 |
| instruction fetch | 427 | 433 | 419 | 418 | 413 |
| load/store unit | 154 | 161 | 158 | 151 | 159 |
| register file | 109 | 109 | 109 | 109 | 109 |
| total | 3,284 | 4,939 | 6,186 | 7,501 | 9,201 |

PMP flip-flops are all in the CSRs: 38 per entry.

The whole system by block is in [demo-system.md](demo-system.md).

## What limits the clock

- **Core alone:** the ten performance counters, with or without PMP, on both devices.
- **Whole system with PMP:** on the A100T the path from the instruction register through the core and the PMP check to the write enables of
  the RAM. On the K160T similar paths, to the RAM's write
  enables (8 entries) or to the send buffers of the UART and SPI (4, 12, 16).
- The core's own clock therefore does not tell how fast the system runs.

Data: `results/area_totals.csv` (both devices), `results/area_modules.csv` (also the demo system by module), reports in
`results/synth/demo-*`. Scripts: `scripts/synth_ibex.sh`, `scripts/synth_demo.sh`, `scripts/collect_area.py`.
