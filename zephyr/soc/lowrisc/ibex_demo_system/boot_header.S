/* First 256 bytes of RAM. Ibex starts at boot address + 0x80 = 0x100080, with mtvec pointing to the boot
 * address; Zephyr's __start then installs its own vector table. Until then, any trap stops at offset 0. */
#include <zephyr/toolchain.h>

GTEXT(__boot_header)
GTEXT(__start)

SECTION_VAR(boot_header, __boot_header)
	.option push
	.option norvc
	j __boot_header
	.org 0x80
	j __start
	.org 0x100
	.option pop
