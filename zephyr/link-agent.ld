/* The update agent with a Zephyr image, on the patched demo system (256 KiB RAM). scripts/build_zephyr_agent.sh links the agent's
 * objects and the finished Zephyr image (zephyr.bin) with this script.
 *
 *   0x100000  image      144 KiB  Zephyr: signed image, then its .bss and stacks (zephyr/agent.overlay)
 *   0x124000  package      8 KiB  update package (unprotected)
 *   0x126000  anchor       1 KiB  trust anchor                             PMP entry 0: locked R
 *   0x128000  agent_text  32 KiB  agent code and constants                 PMP entry 1: locked R X
 *   0x130000  agent       64 KiB  agent data, device secret, stack         PMP entry 2: locked ---
 *
 * 64 KiB of agent data are enough for the reference verify of ML-DSA-44 and -65, not for -87.
 */
OUTPUT_ARCH(riscv)
ENTRY(_entry_point)

MEMORY
{
    image      : ORIGIN = 0x00100000, LENGTH = 0x24000
    package    : ORIGIN = 0x00124000, LENGTH = 0x02000
    anchor     : ORIGIN = 0x00126000, LENGTH = 0x00400
    agent_text : ORIGIN = 0x00128000, LENGTH = 0x08000
    agent      : ORIGIN = 0x00130000, LENGTH = 0x10000
}

_entry_point      = ORIGIN(image) + 0x80;
reset_handler     = ORIGIN(image) + 0x84;         /* boot_header.S: j __start */
_image_limit      = ORIGIN(package);
_staging_start    = 0;                            /* no staging region */
_staging_size     = 0;
_agent_text_start = ORIGIN(agent_text);
_agent_stack_top  = ORIGIN(agent) + LENGTH(agent);

/* PMP configuration, as in platforms/ibex-demo-system/link-mldsa-ref.ld */
_pmpaddr0 = (ORIGIN(anchor)     | (LENGTH(anchor)     / 2 - 1)) >> 2;
_pmpaddr1 = (ORIGIN(agent_text) | (LENGTH(agent_text) / 2 - 1)) >> 2;
_pmpaddr2 = (ORIGIN(agent)      | (LENGTH(agent)      / 2 - 1)) >> 2;
_pmpcfg0  = 0x99 | (0x9D << 8) | (0x98 << 16);

SECTIONS
{
    .image : { _image_start = .; KEEP(*(.zephyr_image)) } > image
    .agent_text : {
        KEEP(*(.agent_vectors))
        . = 0x200;                                /* agent_reset at a fixed address, for boot_header.S */
        *(.agent_text .agent_text.*)
        *(.text .text.* .rodata .rodata.* .srodata .srodata.*)
        . = ALIGN(4);
        _agent_text_end = .;
    } > agent_text
    .agent : {
        KEEP(*(.agent_data .agent_data.*))
        *(.data .data.* .sdata .sdata.*)
        . = ALIGN(4);
        _agent_bss_start = .;
        *(.bss .bss.* .sbss .sbss.* COMMON)
        . = ALIGN(16);
        _agent_bss_end = .;
    } > agent
    _agent_stack_bottom = _agent_bss_end;
    .anchor : { KEEP(*(.anchor)) } > anchor
    .package : { KEEP(*(.package)) } > package
}
/* fixed addresses the Zephyr side uses: boot_header.S jumps to agent_reset, the isolation test reads the secret */
ASSERT(agent_reset == 0x00128200, "agent_reset moved: change QUASAR_AGENT_RESET in boot_header.S")
ASSERT(platform_agent_secret == 0x00130000, "platform_agent_secret moved: change zephyr/apps/usermode")
