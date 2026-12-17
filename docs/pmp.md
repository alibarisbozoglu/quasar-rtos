# How PMP works, and how many entries we need

PMP (Physical Memory Protection) is the part of a RISC-V core that decides which memory each piece of software may read, write or
execute. Ibex implements it as an option.

## Region and entry

- A **region** is a piece of memory with one set of permissions, for example "the update agent's data: no access". It is what
  software wants to protect.
- An **entry** is a hardware slot in the core that describes one address range: an address register (`pmpaddr`) and 8 bits of
  settings (`pmpcfg`). The number of entries is fixed when the hardware is built, and it is what costs area.

One region takes **one or two entries**, depending on its size and address:

| Region | Mode | Entries |
|---|---|---:|
| Size is a power of two, and the address is a multiple of the size (64 KiB at 0x130000) | NAPOT | 1 |
| Any other size or address (37 KiB at 0x121000) | TOR: one entry holds the start, the next one the end | 2 |
| Starts exactly where the previous entry's range ends | TOR, sharing that address | 1 |

Ibex calls its parameter `PMPNumRegions`, but it counts entries. Our documents say **entries** for the hardware size; file names
and commands keep Ibex's name.

## What the core does

1. On every instruction fetch, load and store, Ibex compares the address with all entries at the same time. This is why every
   entry costs logic (about 350 LUTs), and why PMP costs no clock cycles.
2. The **lowest-numbered** entry that matches decides. Later entries are ignored.
3. If the entry does not allow the access, the core traps instead of doing it: `mcause` 1 (fetch), 5 (load) or 7 (store).
4. If no entry matches, machine mode (M-mode) is allowed and user mode (U-mode) is refused.

Each entry has these settings:

| Setting | Meaning |
|---|---|
| R, W, X | read, write, execute allowed |
| A | off, NAPOT, TOR, or a single 4-byte word |
| L (lock) | the entry cannot be changed until the next reset, and it also applies to M-mode |

The lock matters most for us. Without it, an entry only restricts U-mode, and M-mode code can change it at any time.

## Two ways to use it

| | Locked by the update agent | Zephyr user mode |
|---|---|---|
| Protects | the agent's key hash, code and data from all software that runs later | threads from each other, and the kernel from threads |
| When entries are set | once, before the RTOS starts | at every switch to a user thread |
| Application runs in | M-mode, nothing to change | U-mode; kernel functions through system calls |
| RTOS | any; FreeRTOS and Zephyr tested | Zephyr only (FreeRTOS has no PMP support on RISC-V) |

## How many entries each setup needs

The update agent needs **3**: trust anchor (read), agent code (read, execute), agent data (no access). Each is one NAPOT entry.

Zephyr user mode needs enough for the thread that needs the most. Entries are rewritten at every thread switch, so the
**number of threads does not matter**:

| What | Aligned to a power of two | Not aligned |
|---|---:|---:|
| Kernel and application code (read, execute) | 1 | 1-2 |
| Stack of the running user thread | 1 | 1-2 |
| Each memory partition of that thread (a shared buffer, a peripheral) | 1 | 1-2 |
| Data execution prevention (default from 8 entries) | 2 | 2 |
| Interrupt stack guard (optional) | 1 | 1-2 |
| Null pointer detection (optional) | 1 | 1 |

Both together is the **sum**, because the agent's entries stay locked. Measured on the RTL model:

| Setup | Entries used | Hardware to build |
|---|---:|---:|
| FreeRTOS or Zephyr, no PMP | 0 | 0 |
| Update agent, then FreeRTOS | 3 | 4 |
| Update agent, then Zephyr without user mode | 3 | 4 |
| Zephyr user mode, small thread, aligned, no data execution prevention | 3 | 4 |
| Zephyr user mode, ML-DSA verify in a thread, not aligned | 8 | 8 |
| **Update agent + Zephyr user mode, small thread, aligned** | **8** (3 + 5) | **8**, none free |
| **Update agent + Zephyr user mode, ML-DSA verify in a thread, not aligned** | **11** (3 + 8) | **12** |

So the agent and user mode together fit in 8 entries only if memory is aligned and each thread has one partition. With 12 there is
room for more. We build in steps of 4 because Zephyr handles entries in groups of 4.

For this combination Zephyr must leave the first entries alone: it normally writes its own entries from number 0, where the
agent's locked ones are. `zephyr/patches/0001-pmp-reserved-slots.patch` adds that (one line, off by default). The agent has to
keep the lowest numbers: an unlocked entry with a lower number would win over the lock.

## Does PMP change how much RAM we need?

**The entries themselves: almost nothing.** They are registers in the core (38 flip-flops each), not RAM. Zephyr keeps a copy of
them per thread: our ML-DSA-44 test program grows by 256 bytes for every 4 entries (109,840 / 110,096 / 110,352 B with 8 / 12 / 16).

**What does cost RAM** is using them:

| ML-DSA-44 verify on Zephyr, whole program (code, data, stacks) | RAM |
|---|---:|
| No PMP, kernel thread | 83,936 B |
| User mode, not aligned (8 entries) | 109,840 B |
| User mode, aligned to powers of two (enough with 4 entries) | 266,240 B |

Aligning is expensive here because the verify needs a 37 KB stack, which grows to a 64 KiB block that must also start at a multiple
of 64 KiB. This version does not fit in 256 KiB. So it is the other way around: **fewer** entries can need more RAM, and more
entries let us avoid the padding.

The update agent's data is padded the same way: with ML-DSA-44 it needs 37 KB and gets a 64 KiB region. The unused fourth entry could
give it an exact size instead, at no extra area. We have not done this.

## What PMP does not stop

- **The debug module.** Its bus port does not go through the core, so JTAG can read and write all memory, including locked regions.
  A product must switch debug access off or protect it.
- **Any other bus master.** The demo system has none, but a DMA engine or an accelerator with its own bus port would also bypass
  PMP.
- **M-mode code against unlocked memory.** FreeRTOS tasks can still write to each other's memory.
