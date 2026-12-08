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
