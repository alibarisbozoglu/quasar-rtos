/* As link.ld, for the patched demo system (256 KiB RAM): the data region (FreeRTOS heap) moves to the upper 128 KiB
 * and the image may use the freed space. For apps with large task stacks (apps/mldsa-verify/app.mk selects it).
 *
 *   0x100000 image 48 KiB | 0x10C000 staging | 0x114000 agent_text | 0x118000 agent | 0x11C000 package
 *   0x11E000 anchor | 0x11F000 stack | 0x120000 data 128 KiB
 */
OUTPUT_ARCH(riscv)
ENTRY(_entry_point)

MEMORY
{
    image      : ORIGIN = 0x00100000, LENGTH = 0x0C000   /* 48 KiB */
    data       : ORIGIN = 0x00120000, LENGTH = 0x20000   /* 128 KiB */
    staging    : ORIGIN = 0x0010C000, LENGTH = 0x08000   /* 32 KiB */
    agent_text : ORIGIN = 0x00114000, LENGTH = 0x04000   /* 16 KiB */
    agent      : ORIGIN = 0x00118000, LENGTH = 0x04000   /* 16 KiB */
    package    : ORIGIN = 0x0011C000, LENGTH = 0x02000   /*  8 KiB */
    anchor     : ORIGIN = 0x0011E000, LENGTH = 0x00400   /*  1 KiB */
    stack      : ORIGIN = 0x0011F000, LENGTH = 0x01000   /*  4 KiB */
}

_stack_start              = ORIGIN(stack) + LENGTH(stack);
__freertos_irq_stack_top  = _stack_start;
_heap_end                 = ORIGIN(data) + LENGTH(data);
_image_limit              = ORIGIN(staging);          /* the agent accepts images up to here */
_staging_start            = ORIGIN(staging);
_staging_size             = LENGTH(staging);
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
        *lib_boot-agent_*.o(.text .text.* .rodata .rodata.* .srodata .srodata.*)
        *platforms_*_agent_console.c.o(.text .text.* .rodata .rodata.* .srodata .srodata.*)
        *third_party_dilithium_ref_*.o(.text .text.* .rodata .rodata.* .srodata .srodata.*)
        *lib_mldsa-lowmem_*.o(.text .text.* .rodata .rodata.* .srodata .srodata.*)
        . = ALIGN(4);
        _agent_text_end = .;
    } > agent_text

    .agent : {
        *(.agent_data .agent_data.*)
        *lib_boot-agent_*.o(.data .data.* .sdata .sdata.*)
        *platforms_*_agent_console.c.o(.data .data.* .sdata .sdata.*)
        *third_party_dilithium_ref_*.o(.data .data.* .sdata .sdata.*)
        *lib_mldsa-lowmem_*.o(.data .data.* .sdata .sdata.*)
        . = ALIGN(4);
        _agent_bss_start = .;
        *lib_boot-agent_*.o(.bss .bss.* .sbss .sbss.* COMMON)
        *platforms_*_agent_console.c.o(.bss .bss.* .sbss .sbss.* COMMON)
        *third_party_dilithium_ref_*.o(.bss .bss.* .sbss .sbss.* COMMON)
        *lib_mldsa-lowmem_*.o(.bss .bss.* .sbss .sbss.* COMMON)
        . = ALIGN(16);
        _agent_bss_end = .;
    } > agent
    _agent_stack_bottom = _agent_bss_end;          /* the agent stack takes the rest of the agent region */

    .anchor : { KEEP(*(.anchor)) } > anchor
    .package : { KEEP(*(.package)) } > package

    /* The signed image: code, constants, and the initial values of .data (its load address, right after the
     * constants). The application never writes to it: startup.S copies .data to its run-time address in the
     * data region, so after a warm reset the image still verifies. */
    .text : {
        _image_start = .;
        KEEP(*(.vectors))
        . = ALIGN(4);
        *(.text.reset_handler)
        *(.text .text.*)
        . = ALIGN(4);
        *(.srodata .srodata.*)
        *(.rodata .rodata.*)
        . = ALIGN(8);                   /* = the strictest .data alignment, so .data's load image follows
                                           without a gap (a gap would be hashed but never loaded) */
    } > image

    /* Order in the data region: .data/.sdata (initial values from the image), then .sbss and .bss.
     * __global_pointer$ is 2 KiB into the region, so the small variables and the start of .bss are reachable
     * in one instruction. startup.S clears .sbss and .bss. */
    .data : {
        _data_start = .;
        *(.data .data.*)
        *(.sdata .sdata.*)
        . = ALIGN(4);
        _data_end = .;
    } > data AT > image
    _data_load = LOADADDR(.data);
    _image_end = LOADADDR(.data) + SIZEOF(.data);
    __global_pointer$ = _data_start + 0x800;

    .sbss (NOLOAD) : {
        _sbss_start = .;
        *(.sbss .sbss.*)
        . = ALIGN(4);
        _sbss_end = .;
    } > data

    .bss (NOLOAD) : {
        . = ALIGN(4);
        _bss_start = .;
        *(.bss .bss.*)
        *(COMMON)
        . = ALIGN(4);
        _bss_end = .;
    } > data

    _end = .;
}
