/* Ibex Simple System: 1 MiB RAM at 0x100000 (ibex_simple_system.sv). Code, data, .bss, then the newlib
 * heap (_sbrk) up to the anchor. Below the stack are the two regions of the boot stage (agent.c), each
 * aligned to its size so one NAPOT PMP entry covers it: the trust anchor (4 KiB) and the agent (32 KiB). The stack at the top of RAM is used by main() and, once the scheduler
 * runs, by interrupts and exceptions (__freertos_irq_stack_top). Task stacks come from the FreeRTOS heap
 * (configTOTAL_HEAP_SIZE, in .bss). */
OUTPUT_ARCH(riscv)
ENTRY(_entry_point)

MEMORY
{
    ram    : ORIGIN = 0x00100000, LENGTH = 0xEF000   /* 956 KiB */
    anchor : ORIGIN = 0x001EF000, LENGTH = 0x01000   /*   4 KiB, PMP entry 0 */
    agent  : ORIGIN = 0x001F0000, LENGTH = 0x08000   /*  32 KiB, PMP entry 1 */
    stack  : ORIGIN = 0x001F8000, LENGTH = 0x08000   /*  32 KiB */
}

_stack_start              = ORIGIN(stack) + LENGTH(stack);
__freertos_irq_stack_top  = _stack_start;
_heap_end                 = ORIGIN(anchor);
_anchor_start             = ORIGIN(anchor);
_anchor_size              = LENGTH(anchor);
_agent_start              = ORIGIN(agent);
_agent_size               = LENGTH(agent);
_entry_point              = _vectors_start + 0x80;

/* Spike-style tohost = SIM_CTRL_CTRL (writing 1 ends the simulation), as in the Ibex examples */
tohost   = 0x20008;
fromhost = _stack_start + 0x10;

SECTIONS
{
    .vectors : { KEEP(*(.vectors)) } > ram

    .text : {
        . = ALIGN(4);
        *(.text.reset_handler)
        *(.text .text.*)
    } > ram

    .rodata : {
        . = ALIGN(4);
        *(.srodata .srodata.*)
        *(.rodata .rodata.*)
    } > ram

    .data : {
        . = ALIGN(4);
        *(.data .data.*)
        __global_pointer$ = . + 0x800;
        *(.sdata .sdata.*)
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

    .anchor : { KEEP(*(.anchor)) } > anchor
    .agent : {
        *(.agent_text .agent_text.*)
        . = ALIGN(4);
        *(.agent_data .agent_data.*)
    } > agent
}
