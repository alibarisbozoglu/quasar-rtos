/* Contents of the boot agent's regions, defined apart from agent.c on purpose: agent.c sees only extern
 * declarations, so the compiler cannot fold reads of the placeholders below into constants (the build
 * replaces their contents after linking, which the compiler does not know).
 *
 * The anchor and package placeholders have the exact sizes of their formats; tools/ota-sign writes the real
 * contents into the ELF (mk/boot-agent.mk). A non-zero first byte keeps them out of .bss-like sections. */
#include <stdint.h>
#include "ota_format.h"

/* writable by the agent only (PMP read-only once locked): it raises min_svn when it installs an update */
__attribute__((section(".anchor"), used, aligned(4)))
uint32_t platform_anchor[sizeof(ota_anchor_t) / 4] = { 0xffffffffu };

__attribute__((section(".package"), used, aligned(4)))
uint8_t platform_package[sizeof(ota_package_t)] = { 0xff };   /* writable: an installed update replaces it */

/* Device secret (a stand-in for a device key, e.g. the ML-KEM key of REQ-OTA-KEY-03): no access after boot */
__attribute__((section(".agent_data")))
uint32_t platform_agent_secret[8] = {
    0x51554153, 0x41522d49, 0x54552d54, 0x312e352d, 0x6b65792d, 0x30303031, 0xa5a5a5a5, 0x5a5a5a5a,
};
