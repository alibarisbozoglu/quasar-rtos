/* Boot stage: a stand-in for the OTA update agent (T1.2 REQ-OTA-AUTH-04) and the PMP lock.
 *
 * Runs from startup.S after .bss is cleared and before main(), in M-mode, i.e. before FreeRTOS exists.
 *   1. The "agent" checks its device secret against the trust anchor (a stand-in for verifying an image
 *      and unwrapping a key; the real verifier would sit here).
 *   2. With PLATFORM_PMP_LOCK (make PMP_LOCK=1, needs an Ibex with PMPEnable=1, e.g. maxperf-pmp) it
 *      programs two locked PMP entries, then returns to startup.S, which calls main():
 *        entry 0  anchor  4 KiB  locked, R      trust anchor: readable, never writable
 *        entry 1  agent  32 KiB  locked, ---    agent code, data and secrets: no access at all
 *      Locked entries apply to M-mode as well and only a reset clears them, so FreeRTOS (all M-mode,
 *      unchanged) can no longer read the secret, call the agent or rewrite the anchor.
 * Memory regions: link.ld (anchor 0x1EF000, agent 0x1F0000).
 */
#include <stdint.h>
#include "platform.h"

#define AGENT_TEXT __attribute__((section(".agent_text"), noinline))
#define AGENT_DATA __attribute__((section(".agent_data")))

/* ---------------------------------------------------------------- regions (contents) */
/* Trust anchor: FNV-1a hash of the device secret (a stand-in for a root key hash in ROM/OTP). */
__attribute__((section(".anchor"), used))
const uint32_t platform_anchor[4] = { 0x2933f21eu, 0x00000001u /* anchor version */, 0, 0 };

/* Device secret: 32 bytes, only for the agent. */
AGENT_DATA uint32_t platform_agent_secret[8] = {
    0x51554153, 0x41522d49, 0x54552d54, 0x312e352d, 0x6b65792d, 0x30303031, 0xa5a5a5a5, 0x5a5a5a5a,
};
AGENT_DATA static uint32_t agent_status;

/* ---------------------------------------------------------------- agent code */
/* FNV-1a over the secret, compared with the anchor. Self-contained: no calls out of the agent region. */
AGENT_TEXT int platform_agent_entry(void)
{
    uint32_t h = 0x811c9dc5u;
    const uint8_t *p = (const uint8_t *)platform_agent_secret;
    for (unsigned i = 0; i < sizeof platform_agent_secret; i++) {
        h ^= p[i];
        h *= 0x01000193u;
    }
    agent_status = (h == platform_anchor[0]) ? 1 : 2;
    return agent_status == 1;
}

/* ---------------------------------------------------------------- PMP */
extern char _anchor_start[], _anchor_size[], _agent_start[], _agent_size[];

#define PMP_R      0x01u
#define PMP_W      0x02u
#define PMP_X      0x04u
#define PMP_NAPOT  0x18u
#define PMP_L      0x80u

static int locked;
int platform_isolation_locked(void) { return locked; }

int platform_isolation_regions(platform_region_t *out, int max)
{
    const platform_region_t r[] = {
        { "anchor", (uintptr_t)_anchor_start, (uint32_t)(uintptr_t)_anchor_size, 1, 0, 0 },   /* entry 0 */
        { "agent",  (uintptr_t)_agent_start,  (uint32_t)(uintptr_t)_agent_size,  0, 0, 0 },   /* entry 1 */
    };
    int n = 0;
    for (; n < (int)(sizeof r / sizeof r[0]) && n < max; n++)
        out[n] = r[n];
    return n;
}

#if PLATFORM_PMP_LOCK
#define CSRR(csr) ({ uint32_t v_; __asm volatile("csrr %0, " #csr : "=r"(v_)); v_; })
#define CSRW(csr, v) __asm volatile("csrw " #csr ", %0" :: "r"((uint32_t)(v)) : "memory")

/* NAPOT address: base and size a power of two, base aligned to size */
static uint32_t napot(uintptr_t base, uintptr_t size) { return (uint32_t)((base | (size / 2 - 1)) >> 2); }

static uint32_t want_cfg0, want_addr0, want_addr1;

static void pmp_lock(void)
{
    want_addr0 = napot((uintptr_t)_anchor_start, (uintptr_t)_anchor_size);
    want_addr1 = napot((uintptr_t)_agent_start, (uintptr_t)_agent_size);
    want_cfg0  = (uint32_t)(PMP_L | PMP_NAPOT | PMP_R)    /* entry 0: anchor, R   */
               | (uint32_t)(PMP_L | PMP_NAPOT) << 8;      /* entry 1: agent,  --- */
    CSRW(pmpaddr0, want_addr0);
    CSRW(pmpaddr1, want_addr1);
    CSRW(pmpcfg0, want_cfg0);                             /* cfg last: locking also freezes the addresses */
    __asm volatile("fence.i" ::: "memory");
    locked = CSRR(pmpcfg0) == want_cfg0 && CSRR(pmpaddr0) == want_addr0 && CSRR(pmpaddr1) == want_addr1;
}

/* Try to undo the lock the way M-mode software would: clear the entries and their addresses.
 * Returns 1 if the configuration is unchanged afterwards (the writes were ignored), 0 if it changed. */
int platform_isolation_tamper(void)
{
    if (!locked)
        return -1;
    CSRW(pmpcfg0, 0);
    CSRW(pmpaddr0, 0);
    CSRW(pmpaddr1, 0xffffffffu);
    CSRW(0x747, 0x4);                                     /* RLB (rule-locking bypass): ignored once locked */
    return CSRR(pmpcfg0) == want_cfg0 && CSRR(pmpaddr0) == want_addr0 && CSRR(pmpaddr1) == want_addr1;
}
#else
int platform_isolation_tamper(void) { return -1; }
#endif

/* ---------------------------------------------------------------- boot stage */
void platform_boot(void)
{
    uint64_t c0 = platform_cycles();
    int ok = platform_agent_entry();
#if PLATFORM_PMP_LOCK
    pmp_lock();
#endif
    platform_printf("boot agent %s, PMP %s (%lu cycles)\n", ok ? "verified" : "FAILED",
                    locked ? "locked: anchor R, agent ---" : "not used",
                    (unsigned long)(platform_cycles() - c0));
#if PLATFORM_PMP_LOCK
    if (locked)
        platform_printf("boot pmpcfg0=0x%08lx pmpaddr0=0x%08lx pmpaddr1=0x%08lx\n", (unsigned long)CSRR(pmpcfg0),
                        (unsigned long)CSRR(pmpaddr0), (unsigned long)CSRR(pmpaddr1));
#endif
    if (!ok)
        platform_exit(8);
}
