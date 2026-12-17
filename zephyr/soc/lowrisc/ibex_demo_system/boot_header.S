/* First 256 bytes of RAM. Ibex starts at boot address + 0x80 = 0x100080, with mtvec pointing to the boot
 * address; Zephyr's __start then installs its own vector table. Until then, any trap stops at offset 0. */
#include <zephyr/toolchain.h>

/* agent_reset in zephyr/link-agent.ld (which checks it), relative to the start of this image */
#define QUASAR_AGENT_RESET (__boot_header + 0x28200)

GTEXT(__boot_header)
GTEXT(__start)

SECTION_VAR(boot_header, __boot_header)
	.option push
	.option norvc
	j __boot_header
	.org 0x80
#ifdef CONFIG_QUASAR_BOOT_AGENT
	j QUASAR_AGENT_RESET                  /* the update agent; it returns to the next instruction */
#endif
	j __start
	.org 0x100
	.option pop
