# Area of Ibex with FreeRTOS and with Zephyr (2026-12-16)

An RTOS is software and adds no logic. The area differs only through the number of PMP regions the RTOS setup
needs. Device XC7A100T-2, Vivado 2026.1, out of context, post-route.

## Which setup needs how many regions

| Setup | PMP entries used | Regions | Core LUT / FF | Whole demo system LUT / FF |
|---|---|---:|---:|---:|
| FreeRTOS or Zephyr, no PMP | 0 | 0 | 3,073 / 1,396 | 6,422 / 6,137 |
| FreeRTOS + locked update agent | 3 | 4 | 4,644 / 1,550 | 7,586 / 6,294 |
| Zephyr user mode, smallest | 3-4 | 4 | 4,644 / 1,550 | 7,586 / 6,294 |
| Zephyr user mode, 8 regions | 5-8 | 8 | 5,986 / 1,702 | 9,233 / 6,442 |
| Zephyr user mode + locked update agent (estimate, not built) | 8-11 | 12 | 7,257 / 1,854 | 10,608 / 6,595 |
| for reference | | 16 | 9,078 / 2,006 | 12,037 / 6,749 |

All rows: 10 DSP; the whole system also has 64 RAMB36 (256 KiB RAM), independent of PMP.

- FreeRTOS has no PMP support on RISC-V. Its 3 entries are the update agent's, set and locked before it starts.
- Zephyr user mode was run on the RTL model (`zephyr/apps/usermode`: 9 checks, e.g. a user thread reading kernel
  data or the UART must fault). Entries: code 1, user stack 1, one memory partition 1, stack guard 0-1, data
  execution prevention 2 (only with 8 or more regions). Without power-of-two alignment, code, stack and partition
  can take 2 entries each: the ML-DSA verify in a user thread uses all 8.
- With 4 regions, Zephyr's defaults fail (no partition fits; with stack guards it prints nothing).
  `CONFIG_PMP_POWER_OF_TWO_ALIGNMENT=y` makes it pass, with room for only 1-2 partitions per domain. The alignment
  costs RAM: the test image grows from about 50 KB to 75 KB (86 KB with stack guards).
- The combination with the update agent needs a change: Zephyr writes its entries from entry 0, where the agent's
  locked entries are.

## Core by module (LUT)

Synthesis that keeps the module boundaries (`HIER=1`); totals are 1-7 % higher than above.

| Module | 0 | 4 | 8 | 12 | 16 regions |
|---|---:|---:|---:|---:|---:|
| PMP checker | 0 | 1,290 | 2,723 | 3,964 | 5,284 |
| CSRs, with PMP registers | 1,214 | 1,564 | 1,394 | 1,479 | 1,884 |
| ALU, multiplier/divider | 886 | 886 | 886 | 885 | 886 |
| decode, controller | 459 | 461 | 461 | 458 | 433 |
| instruction fetch | 427 | 433 | 419 | 418 | 413 |
| load/store unit | 154 | 161 | 158 | 151 | 159 |
| register file | 109 | 109 | 109 | 109 | 109 |
| total | 3,284 | 4,939 | 6,186 | 7,501 | 9,201 |

PMP flip-flops are all in the CSRs: 38 per region.

## Clock

| Regions | Core alone, 5 ns target | Whole demo system, 20 ns target |
|---:|---:|---:|
| 0 | 74.8 MHz | 56.5 MHz |
| 4 | 74.3 MHz | 47.6 MHz |
| 8 | 74.5 MHz | 47.2 MHz |
| 12 | 71.3 MHz | 43.6 MHz |
| 16 | 74.3 MHz | 44.9 MHz |

- **With PMP the whole system misses its 50 MHz clock on this device** in this flow. The path goes from the
  instruction register through the core to the write enables of the 256 KiB RAM. The core-alone Fmax does not show
  this.
- One run per point with default Vivado strategies; differences of 2-3 MHz are noise.

Data: `results/area_totals.csv`, `results/area_modules.csv` (also the demo system by module), reports in
`results/synth/demo-*`. Scripts: `scripts/synth_ibex.sh`, `scripts/synth_demo.sh`, `scripts/collect_area.py`.
