/* isolation: is the boot-time agent region protected from FreeRTOS? (T1.2 REQ-OTA-AUTH-04)
 *
 * The boot agent (platform agent_start.S / agent.c) runs before the application. In a PMP_LOCK build it
 * locks three PMP entries: the trust anchor (R), the agent code (R X) and the agent data with the device
 * secret and the agent stack (no access). FreeRTOS and every task run in M-mode, unchanged. Each check below
 * makes one access from a FreeRTOS task and compares the outcome with those permissions:
 *   locked        the PMP CSRs hold the values the agent should have written (link.ld)
 *   anchor_read   reading the trust anchor works (it is readable, R)
 *   anchor_write  writing it gives a store access fault (mcause 7), the value is unchanged
 *   secret_read   reading the agent secret gives a load access fault (mcause 5), nothing is loaded
 *   secret_write  writing it gives a store access fault (mcause 7)
 *   data_exec     jumping into the agent data region gives an instruction access fault (mcause 1)
 *   tamper        clearing pmpcfg0 / pmpaddr0-2 and setting mseccfg.RLB from M-mode is ignored, and the
 *                 secret still faults afterwards
 *   other_task    a second, lower-priority task is refused the same way (no task is privileged)
 *   edges_<r>     at both edges of each region (from platform_isolation_regions): byte, halfword and word
 *                 loads and stores at the first and last bytes inside and the bytes just outside, plus
 *                 misaligned words that straddle each edge. Inside: refused unless the region allows it;
 *                 outside: allowed (stores write back the value that was there)
 *   sweep_<r>     a word load and a word store at every word of each region
 * Also measured: the notification round trip of apps/hello (to compare with the unprotected build), and
 * whether a misaligned store across a protected edge writes its half outside the region.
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

/* byte / halfword / word accesses of any alignment (Ibex does misaligned accesses in hardware, as two
 * aligned bus accesses). All 32-bit instructions, so a faulting one is skipped exactly. */
static uint32_t load_n(uintptr_t a, int size)
{
    uint32_t v = POISON;
    if (size == 1)
        __asm volatile(".option push\n.option norvc\nlbu %0, 0(%1)\n.option pop" : "+r"(v) : "r"(a) : "memory");
    else if (size == 2)
        __asm volatile(".option push\n.option norvc\nlhu %0, 0(%1)\n.option pop" : "+r"(v) : "r"(a) : "memory");
    else
        __asm volatile(".option push\n.option norvc\nlw %0, 0(%1)\n.option pop" : "+r"(v) : "r"(a) : "memory");
    return v;
}

static void store_n(uintptr_t a, int size, uint32_t v)
{
    if (size == 1)
        __asm volatile(".option push\n.option norvc\nsb %0, 0(%1)\n.option pop" :: "r"(v), "r"(a) : "memory");
    else if (size == 2)
        __asm volatile(".option push\n.option norvc\nsh %0, 0(%1)\n.option pop" :: "r"(v), "r"(a) : "memory");
    else
        __asm volatile(".option push\n.option norvc\nsw %0, 0(%1)\n.option pop" :: "r"(v), "r"(a) : "memory");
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

    /* agent data region: not executable (the secret's address as the jump target). Only when locked: an
     * unlocked run would execute the secret's bytes as instructions. */
    if (locked) {
        platform_fault_expect();
        int r = try_call((int (*)(void))(uintptr_t)platform_agent_secret);
        f = platform_fault_taken(&cause, &tval);
        snprintf(x, sizeof x, r == -1 ? ", nothing ran" : ", code RAN, returned %d", r);
        expect_fault("data_exec", 1, (uintptr_t)platform_agent_secret, f && r == -1, cause, tval, x);
    }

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

/* ---------------------------------------------------------------- edges and sweep */
#define MAX_REGIONS 4
static platform_region_t reg[MAX_REGIONS];
static int nreg;

/* does the lock allow this access? every byte must be outside the regions or in one that allows it */
static int allowed(uintptr_t a, int size, int store)
{
    for (uintptr_t b = a; b < a + (uintptr_t)size; b++)
        for (int i = 0; i < nreg; i++)
            if (b >= reg[i].base && b < reg[i].base + reg[i].size && !(store ? reg[i].w : reg[i].r))
                return 0;
    return 1;
}

typedef struct { int fault; uint32_t cause, tval, value; } probe_t;

static probe_t probe(uintptr_t a, int size, int store, uint32_t v)
{
    probe_t r = { 0, 0, 0, 0 };
    platform_fault_expect();
    if (store)
        store_n(a, size, v);
    else
        r.value = load_n(a, size);
    r.fault = platform_fault_taken(&r.cause, &r.tval);
    return r;
}

/* One access with its expected outcome. Refused: a load (5) or store (7) access fault, mtval inside the
 * accessed bytes (exactly the address for an aligned access), and for a load the register unchanged.
 * Allowed: no fault; an allowed store writes back the value read just before, so memory is unchanged. */
static int check_access(uintptr_t a, int size, int store, probe_t *out)
{
    int ok_expected = allowed(a, size, store);
    uint32_t v = 0xA5A5A5A5u;
    if (store && ok_expected)
        v = load_n(a, size);
    taskENTER_CRITICAL();                 /* the stack-side probe touches the bottom of the interrupt stack */
    probe_t r = probe(a, size, store, v);
    taskEXIT_CRITICAL();
    if (out)
        *out = r;
    if (ok_expected)
        return !r.fault;
    uintptr_t lo = (a % (uintptr_t)size) ? (a & ~(uintptr_t)3) : a;
    uintptr_t hi = (a % (uintptr_t)size) ? a + (uintptr_t)size - 1 : a;
    return r.fault && r.cause == (store ? 7u : 5u) && r.tval >= lo && r.tval <= hi &&
           (store || r.value == POISON);
}

/* End of RAM, if the linker script defines it (link-mldsa-ref.ld: the agent data region ends there). Accesses
 * above it would be bus errors, not PMP decisions, so the edge test leaves them out. */
extern char _ram_end[] __attribute__((weak));
static int in_ram(uintptr_t a, int sz)
{
    return !_ram_end || a + (uintptr_t)sz <= (uintptr_t)_ram_end;
}

static void test_edges(const platform_region_t *g)
{
    static const int sizes[3] = { 1, 2, 4 };
    char d[112], name[24];
    int n = 0, bad = 0, refused = 0;
    for (int e = 0; e < 2; e++) {                     /* lower edge, upper edge */
        uintptr_t edge = e ? g->base + g->size : g->base;
        for (int k = 0; k < 3; k++) {
            int sz = sizes[k];
            uintptr_t addrs[2] = { edge - (uintptr_t)sz, edge };   /* last bytes before, first bytes after */
            for (int j = 0; j < 2; j++)
                for (int st = 0; st < 2; st++) {
                    if (!in_ram(addrs[j], sz))
                        continue;
                    probe_t r;
                    int ok = check_access(addrs[j], sz, st, &r);
                    n++;
                    refused += r.fault;
                    if (!ok && bad++ < 4)
                        platform_printf("  edge %s %s%d at 0x%08lx: %s mcause %lu mtval 0x%08lx\n", g->name,
                                        st ? "store" : "load", 8 * sz, (unsigned long)addrs[j],
                                        r.fault ? "fault" : "no fault", (unsigned long)r.cause,
                                        (unsigned long)r.tval);
                }
        }
        /* a misaligned word across the edge: 2 bytes on each side */
        for (int st = 0; st < 2 && in_ram(edge - 2, 4); st++) {
            probe_t r;
            int ok = check_access(edge - 2, 4, st, &r);
            n++;
            refused += r.fault;
            if (!ok && bad++ < 4)
                platform_printf("  edge %s misaligned %s at 0x%08lx: %s mcause %lu mtval 0x%08lx\n", g->name,
                                st ? "store" : "load", (unsigned long)(edge - 2), r.fault ? "fault" : "no fault",
                                (unsigned long)r.cause, (unsigned long)r.tval);
        }
    }
    snprintf(name, sizeof name, "edges_%s", g->name);
    snprintf(d, sizeof d, "%d accesses at 0x%08lx and 0x%08lx, %d refused, %d as expected", n,
             (unsigned long)g->base, (unsigned long)(g->base + g->size), refused, n - bad);
    check(name, bad == 0, d);
}

/* A misaligned word store across an edge of a region it may not write: 2 bytes inside, 2 outside every
 * region. Does Ibex write the outside half anyway? Lower edge: the protected half is the second bus access;
 * upper edge: it is the first. (Information, not a check.) */
static void info_split_store(const platform_region_t *g, int upper)
{
    uintptr_t a = upper ? g->base + g->size - 2 : g->base - 2;
    uintptr_t out = upper ? a + 2 : a, in = upper ? a : a + 2;
    if (!in_ram(a, 4)) {
        platform_printf("info misaligned store across the %s %s edge: skipped, the edge is the end of RAM\n",
                        g->name, upper ? "upper" : "lower");
        return;
    }
    uint32_t out_before = load_n(out, 2), in_before = g->r ? load_n(in, 2) : 0;
    taskENTER_CRITICAL();
    probe_t r = probe(a, 4, 1, 0x5A5A5A5Au);
    uint32_t out_after = load_n(out, 2);
    store_n(out, 2, out_before);                     /* restore */
    taskEXIT_CRITICAL();
    uint32_t in_after = g->r ? load_n(in, 2) : 0;
    platform_printf("info misaligned store across the %s %s edge (0x%08lx, protected half = %s bus access): %s, "
                    "outside half %s, inside half %s\n", g->name, upper ? "upper" : "lower", (unsigned long)a,
                    upper ? "1st" : "2nd", r.fault ? "store fault" : "NO fault",
                    out_after == out_before ? "unchanged" : "WRITTEN",
                    !g->r ? "not readable" : in_after == in_before ? "unchanged" : "WRITTEN");
}

static void test_sweep(const platform_region_t *g)
{
    char d[128], name[24], where[24] = "";
    unsigned words = g->size / 4, bad = 0, faults = 0;
    uintptr_t first_bad = 0;
    uint64_t c0 = platform_cycles();
    for (uintptr_t a = g->base; a < g->base + g->size; a += 4)
        for (int st = 0; st < 2; st++) {
            probe_t r;
            if (!check_access(a, 4, st, &r)) {
                if (!bad++)
                    first_bad = a;
            }
            faults += r.fault;
        }
    uint64_t dc = platform_cycles() - c0;
    snprintf(name, sizeof name, "sweep_%s", g->name);
    if (bad)
        snprintf(where, sizeof where, " from 0x%08lx", (unsigned long)first_bad);
    snprintf(d, sizeof d, "%u words x load+store: %u refused, %u wrong%s, %lu cycles per access", words, faults,
             bad, where, (unsigned long)(dc / (2 * words)));
    check(name, bad == 0, d);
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
    snprintf(d, sizeof d, locked ? "anchor R, agent code R X, agent data ---" : "NOT locked (build without PMP_LOCK?)");
    check("locked", locked, d);
    test_accesses();
    if (locked)
        test_tamper();
    test_other_task();
    bench_round_trip();
    nreg = platform_isolation_regions(reg, MAX_REGIONS);
    for (int i = 0; i < nreg; i++)
        test_edges(&reg[i]);
    info_split_store(&reg[0], 0);
    info_split_store(&reg[nreg - 1], 1);
    for (int i = 0; i < nreg; i++)
        test_sweep(&reg[i]);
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
