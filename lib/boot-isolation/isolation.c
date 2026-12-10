/* Application side of the boot-time isolation: what the agent locked (platform.h).
 *
 * The agent (agent_start.S) writes and locks three PMP entries before the application starts; the values come
 * from link.ld (_pmpaddr0..2, _pmpcfg0). The application cannot read any agent state afterwards, so it checks
 * the lock by reading the PMP CSRs back. Only in PMP_LOCK builds: on a core without PMP these CSRs are illegal.
 */
#include <stdint.h>
#include "platform.h"

extern char _anchor_start[], _anchor_size[], _agent_text_start[], _agent_text_size[], _agent_start[], _agent_size[];
extern char _pmpaddr0[], _pmpaddr1[], _pmpaddr2[], _pmpcfg0[];

int platform_isolation_regions(platform_region_t *out, int max)
{
    const platform_region_t r[] = {
        { "anchor", (uintptr_t)_anchor_start, (uint32_t)(uintptr_t)_anchor_size, 1, 0, 0 },          /* entry 0 */
        { "agent_code", (uintptr_t)_agent_text_start, (uint32_t)(uintptr_t)_agent_text_size, 1, 0, 1 }, /* 1 */
        { "agent_data", (uintptr_t)_agent_start, (uint32_t)(uintptr_t)_agent_size, 0, 0, 0 },        /* entry 2 */
    };
    int n = 0;
    for (; n < (int)(sizeof r / sizeof r[0]) && n < max; n++)
        out[n] = r[n];
    return n;
}

#if PLATFORM_PMP_LOCK
#define CSRR(csr) ({ uint32_t v_; __asm volatile("csrr %0, " #csr : "=r"(v_)); v_; })
#define CSRW(csr, v) __asm volatile("csrw " #csr ", %0" :: "r"((uint32_t)(v)) : "memory")

/* entries 0-2 as the agent should have left them (entry 3 of pmpcfg0 unused, so only the low 3 bytes) */
static int pmp_as_locked(void)
{
    return (CSRR(pmpcfg0) & 0xffffffu) == (uint32_t)(uintptr_t)_pmpcfg0 &&
           CSRR(pmpaddr0) == (uint32_t)(uintptr_t)_pmpaddr0 &&
           CSRR(pmpaddr1) == (uint32_t)(uintptr_t)_pmpaddr1 &&
           CSRR(pmpaddr2) == (uint32_t)(uintptr_t)_pmpaddr2;
}

int platform_isolation_locked(void) { return pmp_as_locked(); }

/* Try to undo the lock the way M-mode software would: clear the entries and their addresses and set the
 * rule-locking bypass. Returns 1 if the configuration is unchanged afterwards, 0 if it changed. */
int platform_isolation_tamper(void)
{
    if (!pmp_as_locked())
        return -1;
    CSRW(pmpcfg0, 0);
    CSRW(pmpaddr0, 0);
    CSRW(pmpaddr1, 0xffffffffu);
    CSRW(pmpaddr2, 0);
    CSRW(0x747, 0x4);                                    /* mseccfg.RLB: ignored once entries are locked */
    return pmp_as_locked();
}
#else
int platform_isolation_locked(void) { return 0; }
int platform_isolation_tamper(void) { return -1; }
#endif
