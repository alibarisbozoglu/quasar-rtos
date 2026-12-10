/* Ibex Simple System: 1 MiB RAM at 0x100000 (ibex_simple_system.sv).
 *
 *   0x100000  image      signed application image: vectors, code, constants, initialised data (one output
 *                        section, so the bytes the agent hashes are exactly the bytes in RAM); then .bss and
 *                        the newlib heap (_sbrk) up to the package
 *   0x1E4000  package    12 KiB  update package: manifest, public key, signature (verified data, unprotected)
 *   0x1E7000  anchor      4 KiB  trust anchor                             PMP entry 0: locked R
 *   0x1E8000  agent_text 32 KiB  boot agent code and constants            PMP entry 1: locked R X
 *   0x1F0000  agent      32 KiB  boot agent data, device secret, stack    PMP entry 2: locked ---
 *   0x1F8000  stack      32 KiB  main()'s stack, then the interrupt stack (__freertos_irq_stack_top)
 *
 * Each PMP region is aligned to its size, so one NAPOT entry covers it. Reset runs the agent first
 * (agent_start.S): it verifies the image against the package and the anchor, locks the PMP entries and
 * jumps to reset_handler (startup.S). Agent objects are selected by their object file names (mk/app.mk names
 * objects after their source path): every source in platform.mk AGENT_SRCS must match one of the three
 * object patterns below.
 */
OUTPUT_ARCH(riscv)
ENTRY(_entry_point)

MEMORY
{
    ram        : ORIGIN = 0x00100000, LENGTH = 0xE4000   /* 912 KiB */
    package    : ORIGIN = 0x001E4000, LENGTH = 0x03000   /*  12 KiB */
    anchor     : ORIGIN = 0x001E7000, LENGTH = 0x01000   /*   4 KiB */
    agent_text : ORIGIN = 0x001E8000, LENGTH = 0x08000   /*  32 KiB */
    agent      : ORIGIN = 0x001F0000, LENGTH = 0x08000   /*  32 KiB */
    stack      : ORIGIN = 0x001F8000, LENGTH = 0x08000   /*  32 KiB */
}

_stack_start              = ORIGIN(stack) + LENGTH(stack);
__freertos_irq_stack_top  = _stack_start;
_heap_end                 = ORIGIN(package);
_entry_point              = _vectors_start + 0x80;
_anchor_start             = ORIGIN(anchor);
_anchor_size              = LENGTH(anchor);
_agent_text_start         = ORIGIN(agent_text);
_agent_text_size          = LENGTH(agent_text);
_agent_start              = ORIGIN(agent);
_agent_size               = LENGTH(agent);
_agent_stack_top          = ORIGIN(agent) + LENGTH(agent);

/* PMP configuration written by the agent (NAPOT address = (base | (size/2 - 1)) >> 2) and checked by the
 * application (isolation.c). cfg bytes: L(0x80) | NAPOT(0x18) | X(4) W(2) R(1). */
_pmpaddr0 = (ORIGIN(anchor)     | (LENGTH(anchor)     / 2 - 1)) >> 2;
_pmpaddr1 = (ORIGIN(agent_text) | (LENGTH(agent_text) / 2 - 1)) >> 2;
_pmpaddr2 = (ORIGIN(agent)      | (LENGTH(agent)      / 2 - 1)) >> 2;
_pmpcfg0  = 0x99 | (0x9D << 8) | (0x98 << 16);   /* entry 0 anchor R, 1 agent code R X, 2 agent data --- */

/* Spike-style tohost = SIM_CTRL_CTRL (writing 1 ends the simulation), as in the Ibex examples */
tohost   = 0x20008;
fromhost = _stack_start + 0x10;

SECTIONS
{
    /* agent first, so its input sections are not taken by the image's patterns below */
    .agent_text : {
        KEEP(*(.agent_vectors))
        *(.agent_text .agent_text.*)
        *platforms_ibex-simple-system_agent*.o(.text .text.* .rodata .rodata.* .srodata .srodata.*)
        *third_party_dilithium_ref_*.o(.text .text.* .rodata .rodata.* .srodata .srodata.*)
        *lib_mldsa-lowmem_*.o(.text .text.* .rodata .rodata.* .srodata .srodata.*)
        . = ALIGN(4);
        _agent_text_end = .;
    } > agent_text

    .agent : {
        *(.agent_data .agent_data.*)
        *platforms_ibex-simple-system_agent*.o(.data .data.* .sdata .sdata.*)
        *third_party_dilithium_ref_*.o(.data .data.* .sdata .sdata.*)
        *lib_mldsa-lowmem_*.o(.data .data.* .sdata .sdata.*)
        . = ALIGN(4);
        _agent_bss_start = .;
        *platforms_ibex-simple-system_agent*.o(.bss .bss.* .sbss .sbss.* COMMON)
        *third_party_dilithium_ref_*.o(.bss .bss.* .sbss .sbss.* COMMON)
        *lib_mldsa-lowmem_*.o(.bss .bss.* .sbss .sbss.* COMMON)
        . = ALIGN(16);
        _agent_bss_end = .;
    } > agent
    _agent_stack_bottom = _agent_bss_end;          /* the agent stack takes the rest of the agent region */

    .anchor : { KEEP(*(.anchor)) } > anchor
    .package : { KEEP(*(.package)) } > package

    /* the signed image */
    .text : {
        _image_start = .;
        KEEP(*(.vectors))
        . = ALIGN(4);
        *(.text.reset_handler)
        *(.text .text.*)
        . = ALIGN(4);
        *(.srodata .srodata.*)
        *(.rodata .rodata.*)
        . = ALIGN(4);
        *(.data .data.*)
        __global_pointer$ = . + 0x800;
        *(.sdata .sdata.*)
        . = ALIGN(4);
        _image_end = .;
    } > ram

    .bss (NOLOAD) : {
        . = ALIGN(4);
        _bss_start = .;
        *(.sbss .sbss.*)
        *(.bss .bss.*)
        *(COMMON)
        . = ALIGN(4);
        _bss_end = .;
    } > ram

    _end = .;
}
