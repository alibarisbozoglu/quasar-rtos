# The Ibex demo system: what is in it

The hardware we run FreeRTOS and Zephyr on: lowRISC's `ibex-demo-system`, at commit d37beb7, with our patch
(`hw/ibex-demo-system/`). One 32-bit Ibex core, one RAM and a few simple peripherals on one bus, at 50 MHz.

## Blocks

| Block | Address | Details | Used by us |
|---|---|---|---|
| Ibex core | - | RV32IMC, fast multiplier, M-mode and U-mode, 10 performance counters, 2 hardware breakpoints | yes |
| **PMP** (our patch) | - | 0, 4, 8, 12 or 16 entries; 4 by default. The original has none | yes |
| RAM | 0x00100000 | **256 KiB** (our patch; 128 KiB in the original). Holds code and data, answers in 1 cycle | yes |
| **UART** | 0x80001000 | 115,200 baud, 128-byte buffers for receive and send, interrupt on receive | yes: receives the update; Zephyr's console |
| Timer | 0x80002000 | 64-bit, counts clock cycles, interrupt; the RISC-V `mtime`/`mtimecmp` layout | yes: the RTOS tick |
| **JTAG debug module** | 0x1A110000 | RISC-V debug (pulp `riscv-dbg`): load programs, halt, step, access memory | no; inputs tied off in simulation |
| **Reset controller** (our patch) | 0x80005000 | software resets the core by writing a key; RAM keeps its contents | yes: restart into the update agent |
| GPIO | 0x80000000 | 8 inputs (with debounced copies), 16 outputs | no |
| PWM | 0x80003000 | 12 outputs, 8-bit | no |
| SPI | 0x80004000 | send only: received bytes cannot be read. Meant for the LCD on the Arty board | no |
| Simulation control | 0x00020000 | simulation only: prints characters, ends the run | yes: FreeRTOS and agent output |

Two things can start bus transfers: the core and the debug module. There is no DMA.

### JTAG and UART on an FPGA

- **JTAG:** the Xilinx builds use the FPGA's own JTAG port (through `BSCANE2`), so no extra pins are needed. JTAG is a way around PMP:
  the debug module reads and writes memory without passing through the core.
- **UART:** on the CW305 it is on the ChipWhisperer pins IO1 and IO2. GPIO is reduced to 5 inputs and 1 output there; SPI and PWM
  are not connected.
- The project has board files for the CW305, CW312-A35, Arty A7 and S7, Nexys A7, Boolean, Blackboard and Sonata.
  **There is none for a K160T board** (CW310): it would need a top level, pin constraints and a clock setting.

### What it does not have

Compared with what an update device needs (T1.2):

| Missing | Effect |
|---|---|
| Flash | code, the received update and all data share the one RAM; everything is lost at power-off |
| Boot ROM | the update agent sits in RAM; only PMP protects it |
| OTP or a monotonic counter | the minimum version is kept in RAM until power-off |
| Random number generator, crypto accelerator | all cryptography is software |
| Network interface | updates arrive over the UART |
| Watchdog | a hung application is not restarted |

## Is 256 KiB of RAM needed?

**Not for ML-DSA-44 verify alone. It is for our full update setup**, because the demo system has no flash and everything is in RAM.

| What has to fit, ML-DSA-44 reference verify | RAM | Fits in 128 KiB |
|---|---:|---|
| Zephyr and the verify, kernel thread, no PMP | 84 KB | yes |
| Zephyr and the verify in a user thread, 8 entries | 110 KB | yes |
| FreeRTOS behind the update agent, with a 32 KiB area for received updates | 192 KiB | no |

The last row in detail (`link-mldsa-ref.ld`; our file reserves 128 KiB for the agent's data so that ML-DSA-87 also works):

| Region | KiB | Limited by |
|---|---:|---|
| Application image | 24 | the code has to be in RAM |
| Application data | 24 | FreeRTOS heap |
| Received update | 32 | no flash to store it in |
| Package, trust anchor, main stack | 16 | alignment |
| Agent code | 32 | 16.6 KB of code; a PMP entry covers 16 or 32 KiB |
| Agent data | 64 | 37 KB of stack; a PMP entry covers 32 or 64 KiB |
| **Total** | **192** | |

Where the limits come from:

- **The next step after 128 is 256.** The bus selects the RAM with an address mask, so its size must be a power of two.
- **Block RAM on the FPGA.** 128 KiB takes 32 RAMB36 blocks, 256 KiB takes 64. The A35T has 50, the A100T 135, the K160T 325. 256 KiB
  therefore rules out the A35T; 512 KiB would take 128 blocks and nearly fill the A100T.
- **Not the core.** Ibex can address 4 GiB.
- **Clock speed hardly matters.** With 4 PMP entries, 128 KiB reaches 48.0 MHz on the A100T and 69.6 MHz on the K160T; 256 KiB reaches
  47.6 and 66.7 MHz. The differences are within the noise of single Vivado runs.
- **ML-DSA-65 and 87** need more: 58 and 94 KB of stack for the verify, instead of 37.

A product with flash would keep the code, the received update and the agent's code there. Our 192 KiB would then shrink to the
application's data, the main stack, the package and the agent's data, about 100 KiB.

PMP entries do not change this, see "Does PMP change how much RAM we need?" in [pmp.md](pmp.md).

## Area per block

LUTs on the A100T, from the synthesis that keeps the module boundaries:

| Block | 4 PMP entries | 8 PMP entries |
|---|---:|---:|
| Ibex core | 4,161 | 5,657 |
| JTAG debug module | 1,178 | 1,210 |
| UART | 955 | 956 |
| SPI | 507 | 505 |
| Bus | 446 | 452 |
| PWM | 225 | 238 |
| GPIO | 153 | 154 |
| Timer | 122 | 124 |
| RAM control | 57 | 62 |
| Other | 49 | 51 |
| **Total** | **7,853** | **9,409** |

## Would a board run change the results?

**Cycle counts: no, if the configuration is the same.** The simulation runs the same RTL that goes into the FPGA, clock cycle by clock
cycle, and the RAM answers in one cycle in both. ML-DSA-44 verify should take the same number of cycles. A board run is still worth
doing, as a check of exactly this. The differences are outside the cycle count:

| | Simulation | Board |
|---|---|---|
| Time in ms | calculated from cycles and an assumed clock | depends on the clock the full design reaches |
| Clock | Vivado estimate without pins and clock circuit | has to be set; the board files use 50 MHz |
| Area | the same estimate | slightly more: clock generator, reset, pins |
| Register file | flip-flops | FPGA memory (`RegFileFPGA`), with the same timing |
| Receiving an update | simulated UART | real UART, so the time varies a little |
| Power, side-channel leakage | not available | measurable |

Two changes would alter the cycle counts: running code from **flash** instead of on-chip RAM (slower fetches), or using external
memory. Neither is in this system.

The board files set 50 MHz. With PMP, Vivado estimates 47-48 MHz for the A100T, so that board needs a lower setting, for example
45 MHz (ML-DSA-44 verify: about 104 ms). The K160T estimate is 62-69 MHz, so 50 MHz is possible there. The UART divider and the RTOS
tick are set for 50 MHz and have to be changed with the clock.

## Simulation settings

The models (`scripts/build_sim.sh`) are the same RTL compiled with Verilator:

| Model | PMP entries | RAM | Reset controller |
|---|---:|---:|---|
| `demo` (original, unchanged) | 0 | 128 KiB | no |
| `demo-pmp` | 4 | 256 KiB | yes |
| `demo-pmp8`, `demo-pmp12`, `demo-pmp16` | 8, 12, 16 | 256 KiB | yes |
