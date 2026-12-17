# How FreeRTOS runs on the Ibex Simple System

This document walks through the files in [`platforms/ibex-simple-system/`](../platforms/ibex-simple-system) and
how they and the FreeRTOS RISC-V port work together. The boot agent they start with is shared with the demo
system and lives in [`lib/boot-agent/`](../lib/boot-agent); [`platforms/ibex-demo-system/`](../platforms/ibex-demo-system)
has the same files with its own memory map, timer address and FreeRTOS heap size.

## The big picture

There are three layers. Only the middle one is ours.

| Layer | What it is | Who wrote it |
|---|---|---|
| Hardware model | Ibex core + 1 MiB RAM + a console register + a timer, compiled to C++ by Verilator (`Vibex_simple_system`) | lowRISC, unchanged |
| **Platform glue** ([`platforms/ibex-simple-system/`](../platforms/ibex-simple-system)) | Everything FreeRTOS and the apps need to know about *this* machine, plus the boot agent | **us**, about 900 lines |
| FreeRTOS kernel + RISC-V port | Scheduler, queues, timers, and the generic RISC-V trap and context-switch code | FreeRTOS, unchanged |

The platform has 9 files. Most of them answer five questions FreeRTOS can't answer by itself:

- Where is the memory? → `link.ld`
- How does the CPU start? → `startup.S`
- Where do traps go? → `startup.S` and `freertos_risc_v_chip_specific_extensions.h`
- Where is the timer? → `FreeRTOSConfig.h`
- How do I print, stop or report errors? → `platform.c` and `platform.h`

Plus the compiler flags (`platform.mk`) and the boot agent's console (`agent_console.c`). The boot agent
itself, which verifies the image before it runs, is in `lib/boot-agent` (`agent_start.S`, `agent.c`,
`agent_regions.c`); the application side of its lock is `lib/boot-isolation/isolation.c`.

### The hardware these files target

The memory map comes from the Simple System top level, `ibex_simple_system.sv`, and its shared peripherals:

| Address | What | Used for |
|---|---|---|
| 0x020000 | SIM_CTRL: write a byte to +0x0 and it goes to a log file; write 1 to +0x8 and the simulation ends | console, exit |
| 0x030000 | timer: `mtime` (+0x0, counts once per clock), `mtimecmp` (+0x8). When `mtime ≥ mtimecmp` it raises Ibex's timer interrupt | FreeRTOS tick |
| 0x100000 | 1 MiB RAM. Ibex's boot address is 0x100000 and its first instruction is at **0x100080** | everything |

There is no flash. The simulator writes the ELF file straight into RAM (`--meminit=ram,app.elf`) and
releases reset. The ELF holds the application image, the boot agent, the trust anchor and the signed update
package, each in its own region.

---

## What happens when you run it, step by step

```
build:  platform.mk + mk/app.mk  → compile app + platform + agent + kernel → link with link.ld → app.elf
        → check the agent is self-contained → tools/ota-sign signs the image
        → package and anchor written into app.elf
load:   simulator copies app.elf into RAM
reset:  CPU starts at 0x100080 → j agent_reset
        agent (lib/boot-agent), on its own stack:
          check anchor, key hash, version, image digest, ML-DSA signature
          → REJECT and stop, or: wipe its stack, lock PMP, jump to reset_handler
        startup.S: reset_handler
          zero registers, set gp/sp, set mtvec, copy .data from the image, clear .sbss and .bss
          → main()            (app: create tasks, vTaskStartScheduler)
run:    port sets mtimecmp, enables timer interrupt, jumps into the first task
          every 50,000 cycles: timer interrupt → vector 7 → tick → maybe switch task
          task yields / blocks: ecall → vector 0 → switch task
          unexpected trap: platform.c prints FATAL → exit
end:    app calls platform_exit() → "exit N" → write SIM_CTRL → simulator stops
```

The sections below take each file in the order it comes into play.

---

## 1. [`platform.mk`](../platforms/ibex-simple-system/platform.mk): how to compile for this machine

[`mk/app.mk`](../mk/app.mk) builds any app for any platform by including this file. It sets:

- `PLAT_ARCH = -march=rv32imc_zicsr_zifencei -mabi=ilp32 -mcmodel=medany`. This is the instruction set the
  core supports: 32-bit, multiply, compressed instructions, CSR access. `medany` lets code reach any address
  within ±2 GB, which matters because the agent region sits about 1 MB from the code.
- `PLAT_SRCS`: the platform's own sources (`startup.S`, `platform.c`).
- It then includes [`mk/boot-agent.mk`](../mk/boot-agent.mk), shared by the platforms, which adds:
  - `AGENT_SRCS`: the agent (`lib/boot-agent`), the platform's `agent_console.c`, and the ML-DSA code it needs
    (the pq-crystals reference; with `MLDSA_VERIFY=lowmem` our unofficial low-memory verify instead), plus `lib/boot-isolation/isolation.c`;
  - include paths, `DILITHIUM_MODE` (2, 3 or 5 = ML-DSA-44, -65, -87; default 44), and
    `-fno-tree-loop-distribute-patterns`. That flag stops GCC from turning loops into calls to
    `memset`/`memcpy`, which live in the application image and would make the agent depend on unverified
    code;
  - the build variables and the post-link steps below.
- `PLAT_LDFLAGS`:
  - `-nostartfiles` means "don't use newlib's crt0, we have our own startup";
  - `-T link.ld` is our memory map;
  - `nano.specs` is the small newlib, so printf is about 20 KB instead of 60 KB.
- `FREERTOS_PORT = portable/GCC/RISC-V` and `FREERTOS_HEAP = heap_4.c`, so the platform chooses which FreeRTOS
  port and allocator to use.
- `PMP_LOCK=1`: adds `-DPLATFORM_PMP_LOCK=1`. `OTA_SVN`, `OTA_MIN_SVN` and `OTA_TAMPER` control the package.
  Each combination gets its own output directory (`PLAT_VARIANT`), so variants don't overwrite each other.
- `PLAT_POSTLINK`, run by `mk/app.mk` after linking:
  1. links the agent objects alone (`ld -r`) and fails the build if they reference any symbol outside the
     agent, apart from linker-script addresses and the final jump to `reset_handler`;
  2. extracts the image (`objcopy -O binary -j .text -j .data`: code, constants and the load image of
     `.data`) and runs `tools/ota-sign` on it;
  3. writes the package and the anchor into their sections (`objcopy --update-section`).

**How it was written:** the flags match what Ibex's own example programs use
(`examples/sw/simple_system/common/common.mk`). `zicsr_zifencei` is added because newer GCC requires them to
be named explicitly.

## 2. [`link.ld`](../platforms/ibex-simple-system/link.ld): where everything goes in memory

The linker script turns "a pile of compiled functions and variables" into "this byte goes at this address".
It splits the 1 MiB like this:

```
0x100000  image   512 KiB  .text: the signed image. Vectors (first: Ibex boots at +0x80), code, constants,
                           and right after them the initial values of .data (its load address)
0x180000  data    256 KiB  .data (run-time copy), .sbss, .bss incl. the 64 KiB FreeRTOS heap;
                           newlib heap from _end, for malloc inside printf
0x1C0000  .agent     128 KiB  agent data, device secret, agent stack → PMP entry 2, no access
0x1E0000  free        16 KiB
0x1E4000  .package    12 KiB  update package: manifest, public key, signature (not protected)
0x1E7000  .anchor      4 KiB  trust anchor                         → PMP entry 0, R
0x1E8000  .agent_text 32 KiB  agent code and constants             → PMP entry 1, R X
0x1F0000  free        32 KiB
0x1F8000  stack       32 KiB  main()'s stack, later the interrupt stack
0x200000  end of RAM
```

The signed image is everything from `_image_start` to `_image_end`: the code and constants, then the
load image of `.data` (`.data` is linked `> data AT > image`). The application never writes to it.
`startup.S` copies `.data` to its run-time address in the data region, so after a warm reset (the demo
system's update path) the image in RAM is still exactly the signed bytes. The first version ran `.data` in
place, and the image then failed verification after a reset, because the running program had changed its
globals.

The order inside the data region is `.data`, `.sbss`, `.bss`, with `__global_pointer$` 2 KiB into it, so the
small variables and the start of `.bss` (FreeRTOS's `pxCurrentTCB`, ready lists) are reachable through `gp`
in one instruction.

How agent code gets into the agent region: the agent's output sections come first in the script, and they
select input sections by **object file name** (`*lib_boot-agent_*.o`, `*platforms_*_agent_console.c.o`,
`*third_party_dilithium_ref_*.o`, `*lib_mldsa-lowmem_*.o`). `mk/app.mk` names each object after its source
path, so these patterns match exactly the agent sources. The image's patterns come later and get everything
else.

The important symbols it defines for the other files:

- `_stack_start` is the top of RAM. `startup.S` loads it into `sp`.
- `__freertos_irq_stack_top` is the same address. The FreeRTOS port looks for this exact name and uses it as
  the stack for interrupt handlers (see section 6).
- `_data_load`, `_data_start/_end`, `_sbss_start/_end`, `_bss_start/_end`: what `startup.S` copies and clears.
- `_heap_end` is where newlib's `malloc` must stop: the end of the data region.
- `_image_start`, `_image_end`: the signed bytes; `_image_limit`: the largest image the agent accepts.
- `_staging_start`, `_staging_size`: the staging region for received updates (0 here; the demo system has one).
- `_agent_bss_start/_end`, `_agent_stack_bottom/_top`: the agent's own zeroed data and stack.
- `_pmpaddr0..2`, `_pmpcfg0`: the PMP values, computed by the linker from the region addresses. The agent
  writes them, and `isolation.c` checks them, so the addresses are written down in one place only.
- `tohost` = 0x20008. This is a convention from the Spike simulator that the Ibex tooling also uses to detect
  "program finished".

**Why the protected regions are aligned to their size:** a PMP entry in NAPOT mode can only describe a region
whose size is a power of two and whose start is a multiple of that size. 0x1E8000 is a multiple of 32 KiB, so
one entry covers the whole agent code region.

**How it was written:** it started from Ibex's example `link.ld` (same RAM origin, same `.vectors`-first rule,
same `tohost` trick), with the parts for its crt0 removed and the stack/IRQ-stack symbols FreeRTOS needs
added. The protected regions and the image layout came with the PMP and secure-boot work.

## 3. [`startup.S`](../platforms/ibex-simple-system/startup.S): the first instructions and the trap table

This assembly file has two parts.

### a) The vector table (`.vectors`, at 0x100000)

When a trap happens (an exception or an interrupt), the CPU jumps to the address in the `mtvec` register.
Ibex supports only **vectored mode**:

- every exception goes to `mtvec + 0`;
- interrupt number *i* goes to `mtvec + 4·i`.

So the table is a row of jump instructions:

```
+0x00  j freertos_risc_v_exception_handler        ← all exceptions (ecall, faults, illegal instr.)
+0x04…+0x18  j freertos_risc_v_interrupt_handler  ← interrupts 1–6 (not wired here)
+0x1C  j freertos_risc_v_mtimer_interrupt_handler ← interrupt 7 = machine timer = the tick
+0x20…+0x78  j freertos_risc_v_interrupt_handler  ← 8–30 (incl. Ibex's 15 "fast" interrupts)
+0x80  j agent_reset                              ← where Ibex starts after reset: the boot agent
```

Details:

- `.option norvc` forces every `j` to be 4 bytes. Otherwise the assembler could compress some to 2 bytes and
  the slots would shift.
- The jump targets are the **port's own entry points** in FreeRTOS's `portASM.S`. FreeRTOS V11 added these
  specifically for vectored-mode cores like Ibex, so no trap-handling assembly had to be written.
- One gap: slot 31 (+0x7C, Ibex's non-maskable interrupt) is left empty. The Simple System ties that signal
  to 0, so it never fires. On a real board with an NMI source (for example the proposed RNG alarm), it needs
  a jump too.

The jump at +0x80 is part of the signed image, but it's the only application instruction that runs before
the agent has checked the image. On a board, the boot address would point at the agent's own ROM instead.

### b) `reset_handler`: from the agent to `main()`

The agent jumps here once the image is verified (and, with `PMP_LOCK=1`, the PMP is locked).

1. **Zero registers x1–x31.** A clean start, and it avoids X (unknown) values in simulation.
2. **`la gp, __global_pointer$`** with `.option norelax`. GCC uses `gp` to reach small global variables in a
   single instruction. The `norelax` is needed because otherwise the linker would "optimise" this very
   instruction into a gp-relative access before `gp` holds anything.
3. **`la sp, _stack_start`**: the stack at the top of RAM.
4. **`mtvec = _vectors_start | 1`**: point traps at the table. The `|1` selects vectored mode, which is what
   Ibex expects. The FreeRTOS port doesn't set `mtvec` itself, so this has to be done here.
5. **Copy `.data`, clear `.sbss` and `.bss`.** The initial values of the globals are part of the signed image;
   they're copied to the data region, so the program never changes the signed bytes. C requires uninitialised
   globals to start at 0, so `.sbss` and `.bss` are cleared.
6. **`call main`.** If `main` ever returns, write 1 to SIM_CTRL to stop, then `wfi` forever.

**How it was written:** steps 1–5 follow Ibex's `crt0.S`. The vector table is new: Ibex's example table
points at its own simple handlers, and this one points at FreeRTOS's.

## 4. [`FreeRTOSConfig.h`](../platforms/ibex-simple-system/FreeRTOSConfig.h): configuring the kernel for this machine

Every FreeRTOS project needs this file. The kernel reads it at compile time. The settings that matter:

| Setting | Value | Why |
|---|---|---|
| `configCPU_CLOCK_HZ` | 50 MHz | A simulation has no real clock; mtime counts cycles. 50 MHz is what the Ibex demo system runs at on an Arty, so "1 ms" means a realistic number of cycles |
| `configTICK_RATE_HZ` | 1000 | 1 ms tick, so the timer fires every 50 MHz / 1000 = **50,000 cycles** |
| `configMTIME_BASE_ADDRESS` / `configMTIMECMP_BASE_ADDRESS` | 0x30000 / 0x30008 | **The single most important line.** It tells the generic RISC-V port where the timer is, so the port can program it without any timer code of ours |
| `configUSE_PREEMPTION`, `configUSE_TIME_SLICING` | 1 | A higher-priority task runs immediately; tasks of equal priority share the CPU each tick (what the `preempt` and `slice` checks test) |
| `configTOTAL_HEAP_SIZE` | 64 KiB | Pool for task stacks, queues and timers (`heap_4`). Generous: `hello` uses about 16.5 KB |
| `configMINIMAL_STACK_SIZE` | 256 words = 1 KB | Base stack size; the test tasks use 2× this |
| `configCHECK_FOR_STACK_OVERFLOW` | 2 | On every switch, check the end of the task's stack for a fill pattern, and call a hook if it's damaged |
| `configASSERT` | calls `vAssertCalled` | Kernel internal checks print the file and line, then stop |
| (no `configISR_STACK_SIZE_WORDS`) | – | So the port uses `__freertos_irq_stack_top` from `link.ld` as the interrupt stack |

## 5. [`freertos_risc_v_chip_specific_extensions.h`](../platforms/ibex-simple-system/freertos_risc_v_chip_specific_extensions.h): telling the port about the core

The RISC-V port is generic across all RISC-V chips. It includes a header with this exact name, which each
chip must supply, and asks three things:

- `portasmHAS_MTIME 1`: there is a memory-mapped mtime/mtimecmp, so the port's tick code can use it.
- `portasmHAS_SIFIVE_CLINT 0`: it isn't SiFive's interrupt controller, so don't touch its registers.
- `portasmADDITIONAL_CONTEXT_SIZE 0`, plus empty save/restore macros: a task's state is just the 31 normal
  registers plus `mstatus` and `mepc`. A core with extra state, such as a custom accelerator register file or
  the F extension on HORNET, would have to save it here. **For a HORCRUX or accelerator integration, this is
  where its registers would go.**

**How it was written:** copied from FreeRTOS's template in
`chip_specific_extensions/RISCV_MTIME_CLINT_no_extensions/`, with the CLINT flag set to 0.

## 6. How FreeRTOS uses all of the above

This is not one of our files, but it is the core of the system. With the files above in place, the stock
port does the rest.

- **`vTaskStartScheduler()`**, called from `main()`, creates the idle and timer tasks, then the port:
  1. reads `mtime`, writes `mtimecmp = mtime + 50,000`;
  2. sets bit 7 in `mie` (timer interrupt enable);
  3. `xPortStartFirstTask` loads the first task's saved registers and executes `mret`. That jumps into the
     task with interrupts enabled.

  From then on, `main()`'s stack at the top of RAM is reused as the **interrupt stack**.

- **Tick (every 50,000 cycles):**
  1. `mtime` reaches `mtimecmp` and Ibex takes interrupt 7, i.e. vector `+0x1C`, i.e.
     `freertos_risc_v_mtimer_interrupt_handler`.
  2. It saves all registers of the running task **on that task's own stack**, stores the stack pointer in the
     task's control block (TCB), and switches to the interrupt stack.
  3. It moves `mtimecmp` forward by 50,000, then calls `xTaskIncrementTick()`. If a task woke up (say its
     `vTaskDelay` expired), `vTaskSwitchContext()` picks the highest-priority ready task.
  4. It loads *that* task's stack pointer from its TCB, restores its registers and `mret`s into it.

- **Yield or block** (`taskYIELD`, `xQueueReceive` with nothing in the queue, `ulTaskNotifyTake`…): the kernel
  executes `ecall`. That's an exception, so it goes to vector `+0x00`, the exception handler. The handler sees
  `mcause = 11` ("environment call") and does the same save, pick and restore. This is the "context switch"
  in the benchmark: one round trip = 2 of these, 782 cycles on maxperf.

- **Any other exception** (bad address, illegal instruction, PMP fault): the port calls
  `freertos_risc_v_application_exception_handler`, which `platform.c` provides.

## 7. [`platform.c`](../platforms/ibex-simple-system/platform.c) + [`platform.h`](../platforms/ibex-simple-system/platform.h): the services apps and FreeRTOS call

`platform.h` is the **contract**. Apps include only this file and the FreeRTOS headers, never Ibex-specific
code. A future `platforms/hornet-soc/` provides the same functions, and `apps/hello` builds there unchanged.
That's what makes the cores comparable.

What `platform.c` contains:

- **Console:**
  - `platform_putc` writes one byte to 0x20000, and the simulator appends it to `ibex_simple_system.log`.
  - `platform_printf` formats into a 256-byte buffer with `vsnprintf`, then prints it inside
    `taskENTER_CRITICAL()` (interrupts off) so lines from two tasks don't interleave.
  - This also avoids needing newlib's thread-safe mode (`configUSE_NEWLIB_REENTRANT 0`).
- **Exit:** `platform_exit` disables interrupts (`csrc mstatus, 8` clears MIE), prints `exit N`, writes 1 to
  0x20008, and the simulator stops. `run_sim.sh` then reads the log. The code `N` only appears in that log
  line: SIM_CTRL has no way to pass it on, so the simulator itself always exits with status 0.
- **Cycle counters** (in `platform.h`): `platform_cycles()` and `platform_instret()` read the 64-bit
  `mcycle`/`minstret` CSRs as two 32-bit halves. The "read high, low, high again" loop catches the moment the
  low half overflows between the reads.
- **Trap reporting:**
  - The port calls `freertos_risc_v_application_exception_handler` for any exception that isn't an `ecall`.
    Normally it prints `FATAL exception mcause=… mepc=… mtval=…` and ends with `exit 2`. So a crash never
    hangs the simulator; it tells you the cause (what went wrong), the PC (where) and the faulting address.
  - Unexpected interrupts get the same treatment (`exit 3`).
- **Expected faults (for the PMP test):**
  - A test calls `platform_fault_expect()` first. If a PMP access fault (cause 1, 5 or 7) then happens, the
    handler records it and **returns instead of stopping**.
  - The port already saved `mepc + 4`, so execution continues after the faulting load or store. That's why
    the test uses 32-bit instructions.
  - For a fault on a jump into the protected code, `mepc` is the target itself, so the handler rewrites the
    saved return address in the task's stack frame to the saved `ra`, and the task returns to its caller.
- **FreeRTOS hooks:** `vAssertCalled`, `vApplicationMallocFailedHook` and `vApplicationStackOverflowHook`
  print a FATAL line and end with `exit 4`, `exit 5` and `exit 6`. Each failure has its own code in the log,
  so scripts can tell them apart.
- **newlib syscalls:**
  - Without an OS, newlib's `printf` ends in `_write`, `malloc` in `_sbrk`, and so on. They are implemented
    minimally: `_write` goes to the console, `_sbrk` hands out memory between `_end` and `_heap_end`, and the
    rest are stubs.
  - `-nostartfiles` plus these means no libgloss board support package is needed.

## 8. The boot agent: [`lib/boot-agent/`](../lib/boot-agent) (`agent_start.S`, `agent.c`, `agent_regions.c`) and [`agent_console.c`](../platforms/ibex-simple-system/agent_console.c)

The agent is the update agent of T1.2 AUTH-04: it decides whether the image may run, before any of it runs.
It is shared by the platforms; each platform adds only `agent_console.c` (two functions: print a character,
stop) and its memory map.

**`agent_start.S`**, entered from the reset vector:
1. Clears the registers and sets `sp` to the top of the agent data region. Its own trap vector
   (`.agent_vectors`, 256-byte aligned as Ibex requires) catches any exception during the checks:
   `agent TRAP …`, then stop.
2. Clears the agent's `.bss` and fills its stack with a pattern, to measure the peak stack afterwards.
3. Calls `agent_main` (agent.c), which returns only if the package is accepted.
4. Wipes the whole agent stack, which held the verifier's intermediate values.
5. With `PMP_LOCK=1`: writes `pmpaddr0..2`, then `pmpcfg0` with the lock bits. The agent code region stays
   R X, because the instructions after this write are fetched from it, and Ibex checks every fetch against the
   new configuration.
6. Jumps to `reset_handler` in the verified image.

**`agent.c`**, `agent_main`:
0. On a platform with a staging region (the demo system): if the application has staged an update and marked
   it pending, runs all the checks below on the staged copy. Only if every check passes does it copy the
   staged image and package over the active ones; otherwise it marks the update rejected and changes nothing
   (REQ-OTA-AUTH-05). The staged version must not be below the running image's or the anchor's minimum.
1. Checks the anchor and manifest headers: magic, format, ML-DSA parameter set, and that the manifest's
   address is the image region and its size fits in it.
2. Hashes the package's public key (SHAKE256-256) and compares it with the anchor.
3. Checks the manifest's security version against the anchor's minimum (rollback).
4. Hashes the image in RAM (SHAKE256-512) and compares it with the manifest digest.
5. Verifies the ML-DSA signature over the manifest, with the context string `QUASAR-OTA-manifest-v1`, using
   the reference `crypto_sign_verify`.
6. If every check passed, raises the anchor's minimum to this version, so no older version can follow.
7. Prints the cycles of each step and the peak stack. On any failure it prints `agent REJECT <reason>` and
   stops.

It prints through SIM_CTRL with its own small functions, and divides only 32-bit numbers (the M extension
does that inline), so it needs nothing from libc or libgcc. The build checks this.

**`agent_regions.c`** defines the contents of the regions: the anchor and package placeholders, at the exact
size of their formats, and the device secret. They're in a separate file on purpose. If `agent.c` could see
the placeholders' initial values, GCC would fold the reads into constants (the build replaces the contents
after compiling, which GCC can't know), conclude that the check always fails, and drop the verifier as dead
code. That happened in the first build.

**`isolation.c`** is the application side. After the lock the application can't read any agent state, so
`platform_isolation_locked()` reads the PMP CSRs back and compares them with the linker's values.
`platform_isolation_regions()` describes the three regions for the tests, and `platform_isolation_tamper()`
tries to clear the entries and set `mseccfg.RLB` (the "rule-locking bypass" bit of Ibex's enhanced PMP), then
reports whether anything changed. Nothing does.

---

## How the platform was written

1. **Read the hardware first.** The memory map, the boot address (+0x80), the timer layout and the
   vectored-mode rule come from Ibex's `ibex_simple_system.sv`, the timer RTL and Ibex's docs.
2. **Change nothing upstream.** Both Ibex and FreeRTOS are pinned submodules with no edits. Every adaptation
   goes through the hooks FreeRTOS provides for exactly this purpose: `FreeRTOSConfig.h`, the chip extensions
   header, the weak `application_*_handler` functions, and the `__freertos_irq_stack_top` symbol. Updating
   either upstream later is then just moving the submodule.
3. **Copy, then trim.** `startup.S`, `link.ld` and the flags started from Ibex's own example program, which is
   known to work on this simulator. The extensions header started from FreeRTOS's template.
4. **Fail loudly.** Every unexpected trap, assert, out-of-memory or stack overflow prints a reason and ends the
   simulation with its own `exit N` line. In a simulator, a silent hang costs minutes and tells you nothing.
5. **Verify with an app that tests the port, not just runs on it.** That's `hello`'s six checks: tick timing
   matches `mcycle`, preemption happens inside the call, time slicing shares the CPU, and the mutex loses no
   updates.

To see the system at instruction level, run the simulator once with `+ibex_tracer_enable=1` (instead of `=0`
in `scripts/run_sim.sh`). The trace shows the timer interrupt arriving, the jump through vector 7, the
register saves and the `mret` into the next task.
