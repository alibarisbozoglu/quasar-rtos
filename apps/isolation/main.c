/* isolation: is the boot-time agent region protected from FreeRTOS? (T1.2 REQ-OTA-AUTH-04)
 *
 * The boot stage (platform agent.c) runs before main(). In a PMP_LOCK build it locks two PMP entries:
 * the trust anchor (read-only) and the agent region (code, data, secret: no access). FreeRTOS and every
 * task run in M-mode, unchanged. Each check below makes one access from a FreeRTOS task and expects the
 * hardware to refuse it:
 *   locked        the boot stage reports the entries as locked
 *   anchor_read   reading the trust anchor works (it is readable, R)
 *   anchor_write  writing it gives a store access fault (mcause 7), the value is unchanged
 *   secret_read   reading the agent secret gives a load access fault (mcause 5), nothing is loaded
 *   secret_write  writing it gives a store access fault (mcause 7)
 *   agent_call    calling the agent code gives an instruction access fault (mcause 1)
 *   tamper        clearing pmpcfg0 / pmpaddr0-1 and setting mseccfg.RLB from M-mode is ignored, and the
 *                 secret still faults afterwards
 *   other_task    a second, lower-priority task is refused the same way (no task is privileged)
 * Then the notification round trip of apps/hello is measured, to compare with the unprotected build.
 * Built without PMP_LOCK, the same accesses succeed and the checks fail: that is the comparison.
 */
#include <stdint.h>
#include <stdio.h>
#include "FreeRTOS.h"
#include "task.h"
#include "platform.h"

#define PRIO_CTRL 2
#define STACK     (configMINIMAL_STACK_SIZE * 2)
#define POISON    0xDEADBEEFu

static int failures, locked;
static TaskHandle_t ctrl;

static void check(const char *name, int ok, const char *detail)
{
    platform_printf("check %-12s %s  %s\n", name, ok ? "ok  " : "FAIL", detail);
    if (!ok)
        failures++;
}

/* 32-bit (norvc) accesses: on a fault the port resumes at mepc + 4, i.e. right after them */
static uint32_t try_load(const volatile uint32_t *p)
{
    uint32_t v = POISON;
    __asm volatile(".option push\n.option norvc\nlw %0, 0(%1)\n.option pop" : "+r"(v) : "r"(p) : "memory");
    return v;
}

static void try_store(volatile uint32_t *p, uint32_t v)
{
    __asm volatile(".option push\n.option norvc\nsw %0, 0(%1)\n.option pop" :: "r"(v), "r"(p) : "memory");
}

/* call through jalr so that ra holds the return address when a fetch fault is taken at the target */
static int try_call(int (*fn)(void))
{
    register int a0 __asm("a0") = -1;
    __asm volatile("jalr ra, 0(%1)"
                   : "+r"(a0)
                   : "r"(fn)
                   : "ra", "t0", "t1", "t2", "t3", "t4", "t5", "t6", "a1", "a2", "a3", "a4", "a5", "a6", "a7",
                     "memory");
    return a0;
}

/* one access that should fault with `want` (when locked); prints the check */
static void expect_fault(const char *name, uint32_t want, uintptr_t addr, int faulted, uint32_t cause,
                         uint32_t tval, const char *extra)
{
    char d[128];
    if (faulted)
        snprintf(d, sizeof d, "mcause %lu, mtval 0x%08lx%s", (unsigned long)cause, (unsigned long)tval, extra);
    else
        snprintf(d, sizeof d, "no fault%s", extra);
    check(name, faulted && cause == want && tval == addr, d);
}

static void test_accesses(void)
{
    char d[96], x[64];
    uint32_t cause, tval, v;
    int f;

    /* anchor: readable */
    platform_fault_expect();
    v = try_load(&platform_anchor[1]);
    f = platform_fault_taken(&cause, &tval);
    snprintf(d, sizeof d, "%s, anchor version %lu", f ? "FAULT" : "no fault", (unsigned long)v);
    check("anchor_read", !f && v == 1, d);

    /* anchor: not writable */
    platform_fault_expect();
    try_store((volatile uint32_t *)&platform_anchor[1], 99);
    f = platform_fault_taken(&cause, &tval);
    v = platform_anchor[1];
    snprintf(x, sizeof x, ", anchor version now %lu", (unsigned long)v);
    expect_fault("anchor_write", 7, (uintptr_t)&platform_anchor[1], f && v == 1, cause, tval, x);

    /* secret: not readable */
    platform_fault_expect();
    v = try_load(&platform_agent_secret[0]);
    f = platform_fault_taken(&cause, &tval);
    snprintf(x, sizeof x, ", register %s (0x%08lx)", v == POISON ? "unchanged" : "LOADED", (unsigned long)v);
    expect_fault("secret_read", 5, (uintptr_t)&platform_agent_secret[0], f && v == POISON, cause, tval, x);

    /* agent code: not executable (before secret_write, so an unprotected run still has the secret) */
    platform_fault_expect();
    int r = try_call(platform_agent_entry);
    f = platform_fault_taken(&cause, &tval);
    snprintf(x, sizeof x, r == -1 ? ", agent did not run" : ", agent RAN, returned %d", r);
    expect_fault("agent_call", 1, (uintptr_t)platform_agent_entry, f && r == -1, cause, tval, x);

    /* secret: not writable */
    platform_fault_expect();
    try_store(&platform_agent_secret[7], 0);
    f = platform_fault_taken(&cause, &tval);
    expect_fault("secret_write", 7, (uintptr_t)&platform_agent_secret[7], f, cause, tval, "");
}

static void test_tamper(void)
{
    char d[96];
    uint32_t cause, tval, v;
    int t = platform_isolation_tamper();
    platform_fault_expect();
    v = try_load(&platform_agent_secret[0]);
    int f = platform_fault_taken(&cause, &tval);
    snprintf(d, sizeof d, "PMP config %s, secret read afterwards: %s",
             t == 1 ? "unchanged" : t == 0 ? "CHANGED" : "not locked", f ? "fault" : "NO FAULT");
    check("tamper", t == 1 && f && cause == 5 && v == POISON, d);
}

static volatile int other_faulted;
static volatile uint32_t other_cause, other_value;

static void other_task(void *arg)
{
    uint32_t tval;
    platform_fault_expect();
    other_value = try_load(&platform_agent_secret[1]);
    other_faulted = platform_fault_taken((uint32_t *)&other_cause, &tval);
    xTaskNotifyGive(ctrl);
    vTaskDelete(NULL);
}

static void test_other_task(void)
{
    char d[80];
    xTaskCreate(other_task, "other", STACK, NULL, 1, NULL);
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    snprintf(d, sizeof d, "priority-1 task: %s", other_faulted ? "load access fault" : "secret LOADED");
    check("other_task", other_faulted && other_cause == 5 && other_value == POISON, d);
}

/* same round trip as apps/hello: controller -> high -> controller, 2 context switches */
#define NRT 1000
static TaskHandle_t hi;

static void high_task(void *arg)
{
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        xTaskNotifyGive(ctrl);
    }
}

static void bench_round_trip(void)
{
    xTaskCreate(high_task, "high", STACK, NULL, PRIO_CTRL + 1, &hi);
    uint64_t c0 = platform_cycles(), i0 = platform_instret();
    for (int i = 0; i < NRT; i++) {
        xTaskNotifyGive(hi);
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    }
    uint64_t dc = platform_cycles() - c0, di = platform_instret() - i0;
    vTaskDelete(hi);
    platform_printf("bench notify_round_trip cycles %lu instret %lu  (per round trip, %d runs, 2 switches)\n",
                    (unsigned long)(dc / NRT), (unsigned long)(di / NRT), NRT);
}

static void controller(void *arg)
{
    char d[48];
    snprintf(d, sizeof d, locked ? "anchor R, agent ---" : "NOT locked (build without PMP_LOCK?)");
    check("locked", locked, d);
    test_accesses();
    if (locked)
        test_tamper();
    test_other_task();
    bench_round_trip();
    vTaskDelay(2);
    platform_printf("result %s\n", failures ? "FAIL" : "PASS");
    platform_exit(failures ? 1 : 0);
}

int main(void)
{
    locked = platform_isolation_locked();
    platform_printf("FreeRTOS %s on %s, isolation test\n", tskKERNEL_VERSION_NUMBER, PLATFORM_NAME);
    xTaskCreate(controller, "ctrl", STACK, NULL, PRIO_CTRL, &ctrl);
    vTaskStartScheduler();
    platform_printf("FATAL scheduler returned\n");
    platform_exit(7);
}
