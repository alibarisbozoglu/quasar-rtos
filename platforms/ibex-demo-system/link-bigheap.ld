/* For apps with large task stacks (apps/mldsa-verify/app.mk selects it), on the patched demo system (256 KiB RAM): a
 * 112 KiB data region for the FreeRTOS heap and 64 KiB for the agent, enough for the reference verify of ML-DSA-44 and -65.
 * No staging region.
 *
 *   0x100000 image 32 KiB | 0x108000 agent_text 32 KiB | 0x110000 package | 0x112000 anchor | 0x113800 stack
 *   0x114000 data 112 KiB | 0x130000 agent 64 KiB
 */
OUTPUT_ARCH(riscv)
ENTRY(_entry_point)

MEMORY
{
    image      : ORIGIN = 0x00100000, LENGTH = 0x08000   /* 32 KiB */
    agent_text : ORIGIN = 0x00108000, LENGTH = 0x08000   /* 32 KiB */
    package    : ORIGIN = 0x00110000, LENGTH = 0x02000   /*  8 KiB */
    anchor     : ORIGIN = 0x00112000, LENGTH = 0x00400   /*  1 KiB */
    stack      : ORIGIN = 0x00113800, LENGTH = 0x00800   /*  2 KiB, as on Zephyr */
    data       : ORIGIN = 0x00114000, LENGTH = 0x1C000   /* 112 KiB */
    agent      : ORIGIN = 0x00130000, LENGTH = 0x10000   /* 64 KiB */
}

_stack_start              = ORIGIN(stack) + LENGTH(stack);
__freertos_irq_stack_top  = _stack_start;
_heap_end                 = ORIGIN(data) + LENGTH(data);
_image_limit              = ORIGIN(agent_text);          /* the agent accepts images up to here */
_staging_start            = 0;
_staging_size             = 0;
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
