/* Ibex Simple System support: console, exit, newlib syscalls, FreeRTOS hooks and trap reporting.
 * Console: each byte written to SIM_CTRL_OUT (0x20000) goes to ibex_simple_system.log.
 * Exit: writing 1 to SIM_CTRL_CTRL (0x20008) ends the simulation. */
#include <stdarg.h>
#include <stdio.h>
#include <stddef.h>
#include <sys/stat.h>
#include "FreeRTOS.h"
#include "task.h"
#include "platform.h"

#define SIM_CTRL_OUT  (*(volatile uint32_t *)0x20000)
#define SIM_CTRL_CTRL (*(volatile uint32_t *)0x20008)

void platform_putc(char c) { SIM_CTRL_OUT = (uint8_t)c; }

void platform_puts(const char *s)
{
    while (*s)
        platform_putc(*s++);
}

void platform_printf(const char *fmt, ...)
{
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    /* critical section only around the output, so lines from different tasks do not interleave */
    if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) {
        taskENTER_CRITICAL();
        platform_puts(buf);
        taskEXIT_CRITICAL();
    } else {
        platform_puts(buf);
    }
}

void platform_exit(int code)
{
    __asm volatile("csrc mstatus, 8");   /* interrupts off */
    char buf[24];
    snprintf(buf, sizeof buf, "exit %d\n", code);
    platform_puts(buf);
    SIM_CTRL_CTRL = 1;
    for (;;)
        __asm volatile("wfi");
}

/* ---------------------------------------------------------------- traps the port does not handle */
static uint32_t csr_mcause(void) { uint32_t v; __asm volatile("csrr %0, mcause" : "=r"(v)); return v; }
static uint32_t csr_mepc(void)   { uint32_t v; __asm volatile("csrr %0, mepc"   : "=r"(v)); return v; }
static uint32_t csr_mtval(void)  { uint32_t v; __asm volatile("csrr %0, mtval"  : "=r"(v)); return v; }

/* expected faults (tests): see platform.h */
extern void *volatile pxCurrentTCB;    /* tasks.c: first member = saved stack pointer = saved context */
static volatile int fault_expected, fault_hit;
static volatile uint32_t fault_cause, fault_tval;

void platform_fault_expect(void) { fault_hit = 0; fault_expected = 1; }

int platform_fault_taken(uint32_t *cause, uint32_t *tval)
{
    fault_expected = 0;
    if (cause) *cause = fault_cause;
    if (tval)  *tval = fault_tval;
    return fault_hit;
}

/* called by portASM.S (weak there) for every exception except ecall */
void freertos_risc_v_application_exception_handler(void)
{
    uint32_t cause = csr_mcause();
    /* 1 = instruction, 5 = load, 7 = store access fault (PMP) */
    if (fault_expected && pxCurrentTCB && (cause == 1 || cause == 5 || cause == 7)) {
        fault_cause = cause;
        fault_tval = csr_mtval();
        fault_hit = 1;
        fault_expected = 0;
        /* The port resumes at the saved context word 0 (mepc + 4, i.e. after a 32-bit load / store).
         * A fetch fault happened at the jump target, so resume at the caller instead: word 0 = saved ra
         * (word 2, portContext.h). */
        if (cause == 1) {
            uint32_t *ctx = *(uint32_t **)pxCurrentTCB;
            ctx[0] = ctx[2];
        }
        return;
    }
    char buf[96];
    snprintf(buf, sizeof buf, "\nFATAL exception mcause=%lu mepc=0x%08lx mtval=0x%08lx\n",
             (unsigned long)csr_mcause(), (unsigned long)csr_mepc(), (unsigned long)csr_mtval());
    platform_puts(buf);
    platform_exit(2);
}

/* called by portASM.S (weak there) for interrupts other than the machine timer */
void freertos_risc_v_application_interrupt_handler(void)
{
    char buf[64];
    snprintf(buf, sizeof buf, "\nFATAL unexpected interrupt mcause=0x%08lx\n", (unsigned long)csr_mcause());
    platform_puts(buf);
    platform_exit(3);
}

/* ---------------------------------------------------------------- FreeRTOS hooks */
void vAssertCalled(const char *file, int line)
{
    char buf[128];
    snprintf(buf, sizeof buf, "\nFATAL configASSERT %s:%d\n", file, line);
    platform_puts(buf);
    platform_exit(4);
}

void vApplicationMallocFailedHook(void)
{
    platform_puts("\nFATAL FreeRTOS heap exhausted\n");
    platform_exit(5);
}

void vApplicationStackOverflowHook(TaskHandle_t task, char *name)
{
    (void)task;
    platform_puts("\nFATAL stack overflow in task ");
    platform_puts(name);
    platform_putc('\n');
    platform_exit(6);
}

/* ---------------------------------------------------------------- minimal newlib syscalls */
extern char _end[], _heap_end[];
static char *heap_ptr = _end;

int _write(int fd, const char *buf, int len)
{
    (void)fd;
    for (int i = 0; i < len; i++)
        platform_putc(buf[i]);
    return len;
}
int _read(int fd, char *buf, int len) { (void)fd; (void)buf; (void)len; return 0; }
int _close(int fd) { (void)fd; return -1; }
int _fstat(int fd, struct stat *st) { (void)fd; st->st_mode = S_IFCHR; return 0; }
int _isatty(int fd) { (void)fd; return 1; }
int _lseek(int fd, int off, int whence) { (void)fd; (void)off; (void)whence; return 0; }
int _kill(int pid, int sig) { (void)pid; (void)sig; return -1; }
int _getpid(void) { return 1; }
void _exit(int code) { platform_exit(code); }

void *_sbrk(ptrdiff_t inc)
{
    char *p = (char *)(((uintptr_t)heap_ptr + 7) & ~(uintptr_t)7);
    if (p + inc > _heap_end)
        return (void *)-1;
    heap_ptr = p + inc;
    return p;
}

/* ---------------------------------------------------------------- receiving updates: not on this platform */
void *platform_staging(uint32_t *size) { if (size) *size = 0; return NULL; }
int platform_reset(void) { return -1; }   /* no software reset: the Simple System has no reset controller */
