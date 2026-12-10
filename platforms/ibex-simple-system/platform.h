/* Platform interface used by the apps. Every platform (platforms/<name>/) provides these. */
#ifndef PLATFORM_H
#define PLATFORM_H
#include <stdint.h>

#define PLATFORM_NAME "ibex-simple-system"

void platform_putc(char c);
void platform_puts(const char *s);
/* Print with printf formatting from any task (one line at a time, inside a critical section). */
void platform_printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
/* End the run: prints "exit <code>" and stops the simulation. Does not return. */
void platform_exit(int code) __attribute__((noreturn));

/* ---- boot-time isolation (boot agent, isolation.c). Every platform provides these. */
/* 1 if the boot agent locked its regions (PMP_LOCK build on a core with PMP). */
int platform_isolation_locked(void);
/* Try to undo the lock from software; 1 = configuration unchanged, 0 = changed, -1 = not locked. */
int platform_isolation_tamper(void);
/* Regions the boot stage locks, with their permissions once locked (also returned when not locked: the
 * intended protection, which tests compare against). Returns the number of regions written to out[]. */
typedef struct {
    const char *name;
    uintptr_t base;
    uint32_t size;
    uint8_t r, w, x;
} platform_region_t;
int platform_isolation_regions(platform_region_t *out, int max);
extern const uint32_t platform_anchor[];    /* trust anchor (lib/ota/ota_format.h): read-only once locked;
                                               word 1 is the format version (1) */
extern uint32_t platform_agent_secret[8];   /* device secret in the agent data region: no access once locked */

/* ---- expected access faults (used by tests). After platform_fault_expect(), the next instruction,
 * load or store access fault is recorded instead of ending the run: a faulting load or store is skipped
 * (it must be a 32-bit instruction), a faulting jump returns to its caller (ra). */
void platform_fault_expect(void);
/* 1 if an expected fault was taken since platform_fault_expect(); cause/tval = mcause/mtval. */
int platform_fault_taken(uint32_t *cause, uint32_t *tval);

/* ---- receiving updates. Every platform provides these. */
/* The staging region for a received update (lib/ota/ota_format.h ota_staging_t), or NULL if the platform has
 * none; *size gets its size in bytes. */
void *platform_staging(uint32_t *size);
/* Reset the core into the boot agent, keeping RAM. Does not return if the platform can; returns -1 if not. */
int platform_reset(void);

static inline uint64_t platform_cycles(void)
{
    uint32_t hi, lo, hi2;
    do {
        __asm volatile("csrr %0, mcycleh" : "=r"(hi));
        __asm volatile("csrr %0, mcycle"  : "=r"(lo));
        __asm volatile("csrr %0, mcycleh" : "=r"(hi2));
    } while (hi != hi2);
    return ((uint64_t)hi << 32) | lo;
}

static inline uint64_t platform_instret(void)
{
    uint32_t hi, lo, hi2;
    do {
        __asm volatile("csrr %0, minstreth" : "=r"(hi));
        __asm volatile("csrr %0, minstret"  : "=r"(lo));
        __asm volatile("csrr %0, minstreth" : "=r"(hi2));
    } while (hi != hi2);
    return ((uint64_t)hi << 32) | lo;
}

#endif
