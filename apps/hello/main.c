/* hello: FreeRTOS port check. Runs on any platform (platforms/<name>/platform.h).
 *
 * One controller task runs the tests below one after the other; each prints "check <name> ok|FAIL".
 * At the end it prints "result PASS|FAIL" and calls platform_exit (0 = pass).
 *   tick      xTaskDelayUntil over 10 periods: tick count and mcycle agree with configTICK_RATE_HZ
 *   queue     producer / consumer through a queue, values arrive complete and in order
 *   timer     a one-shot software timer fires after its period (timer service task)
 *   preempt   a higher-priority task woken by a notification runs before the sender continues
 *   slice     two busy tasks of equal priority both get CPU time (time slicing on the tick interrupt)
 *   mutex     two tasks increment a shared counter under a mutex, no update is lost
 * Also printed: cycles per notification round trip (2 context switches), free heap, stack high-water marks.
 */
#include <stdint.h>
#include <stdio.h>
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include "semphr.h"
#include "timers.h"
#include "platform.h"

#define CYCLES_PER_TICK ((uint64_t)configCPU_CLOCK_HZ / configTICK_RATE_HZ)
#define PRIO_CTRL   2
#define STACK       (configMINIMAL_STACK_SIZE * 2)

static int failures;
static TaskHandle_t ctrl;

static void check(const char *name, int ok, const char *detail)
{
    platform_printf("check %-8s %s  %s\n", name, ok ? "ok  " : "FAIL", detail);
    if (!ok)
        failures++;
}

/* wait until a helper task has notified the controller (used as "done") */
static void wait_done(int n)
{
    for (int i = 0; i < n; i++)
        ulTaskNotifyTake(pdFALSE, portMAX_DELAY);
}

/* ---------------------------------------------------------------- tick */
static void test_tick(void)
{
    char d[96];
    TickType_t last = xTaskGetTickCount();
    vTaskDelay(1);                        /* align to a tick edge */
    last = xTaskGetTickCount();
    uint64_t c0 = platform_cycles();
    TickType_t t0 = last;
    for (int i = 0; i < 10; i++)
        xTaskDelayUntil(&last, 5);
    uint64_t dc = platform_cycles() - c0;
    TickType_t dt = xTaskGetTickCount() - t0;
    uint64_t expect = 50 * CYCLES_PER_TICK;
    int ok = dt == 50 && dc + CYCLES_PER_TICK / 10 >= expect && dc <= expect + CYCLES_PER_TICK / 10;
    snprintf(d, sizeof d, "50 ticks = %lu ticks, %lu cycles (expected %lu)",
             (unsigned long)dt, (unsigned long)dc, (unsigned long)expect);
    check("tick", ok, d);
}

/* ---------------------------------------------------------------- queue */
#define NQ 20
static QueueHandle_t q;
static volatile int q_errors, q_received;

static void producer(void *arg)
{
    for (uint32_t i = 0; i < NQ; i++) {
        xQueueSend(q, &i, portMAX_DELAY);
        vTaskDelay(1);
    }
    xTaskNotifyGive(ctrl);
    vTaskDelete(NULL);
}

static void consumer(void *arg)
{
    uint32_t v;
    for (uint32_t i = 0; i < NQ; i++) {
        if (xQueueReceive(q, &v, pdMS_TO_TICKS(100)) != pdPASS || v != i)
            q_errors++;
        else
            q_received++;
    }
    xTaskNotifyGive(ctrl);
    vTaskDelete(NULL);
}

static void test_queue(void)
{
    char d[64];
    q = xQueueCreate(4, sizeof(uint32_t));
    xTaskCreate(consumer, "consumer", STACK, NULL, 1, NULL);
    xTaskCreate(producer, "producer", STACK, NULL, 1, NULL);
    wait_done(2);
    vQueueDelete(q);
    snprintf(d, sizeof d, "%d of %d values in order", q_received, NQ);
    check("queue", q_errors == 0 && q_received == NQ, d);
}

/* ---------------------------------------------------------------- timer */
static volatile TickType_t timer_fired_at;

static void timer_cb(TimerHandle_t t)
{
    timer_fired_at = xTaskGetTickCount();
    xTaskNotifyGive(ctrl);
}

static void test_timer(void)
{
    char d[64];
    TimerHandle_t t = xTimerCreate("oneshot", 7, pdFALSE, NULL, timer_cb);
    TickType_t start = xTaskGetTickCount();
    xTimerStart(t, 0);
    BaseType_t got = ulTaskNotifyTake(pdTRUE, 50);
    TickType_t dt = timer_fired_at - start;
    xTimerDelete(t, 0);
    snprintf(d, sizeof d, "fired after %lu ticks (period 7)", (unsigned long)dt);
    check("timer", got && (dt == 7 || dt == 8), d);
}

/* ---------------------------------------------------------------- preempt + round trip */
#define NRT 1000
static TaskHandle_t hi;
static volatile int hi_ran;

static void high_task(void *arg)
{
    for (int i = 0; i < NRT + 1; i++) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        hi_ran++;
        xTaskNotifyGive(ctrl);
    }
    vTaskDelete(NULL);
}

static void test_preempt(void)
{
    char d[96];
    xTaskCreate(high_task, "high", STACK, NULL, PRIO_CTRL + 1, &hi);
    /* preemption: the give must switch to the higher-priority task before it returns */
    int before = hi_ran;
    xTaskNotifyGive(hi);
    int ran = hi_ran - before;
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    snprintf(d, sizeof d, "higher-priority task ran %s the give returned", ran ? "before" : "AFTER");
    check("preempt", ran == 1, d);
    /* round trips: controller -> high -> controller, 2 context switches each */
    uint64_t c0 = platform_cycles(), i0 = platform_instret();
    for (int i = 0; i < NRT; i++) {
        xTaskNotifyGive(hi);
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    }
    uint64_t dc = platform_cycles() - c0, di = platform_instret() - i0;
    platform_printf("bench notify_round_trip cycles %lu instret %lu  (per round trip, %d runs, 2 switches)\n",
                    (unsigned long)(dc / NRT), (unsigned long)(di / NRT), NRT);
}

/* ---------------------------------------------------------------- slice */
static volatile uint32_t spin[2];
static volatile int spin_stop;

static void spinner(void *arg)
{
    int id = (int)(uintptr_t)arg;
    while (!spin_stop)
        spin[id]++;
    xTaskNotifyGive(ctrl);
    vTaskDelete(NULL);
}

static void test_slice(void)
{
    char d[80];
    vTaskPrioritySet(NULL, PRIO_CTRL + 1);      /* controller above the spinners, so it can stop them */
    xTaskCreate(spinner, "spin0", STACK, (void *)0, PRIO_CTRL, NULL);
    xTaskCreate(spinner, "spin1", STACK, (void *)1, PRIO_CTRL, NULL);
    vTaskDelay(20);
    spin_stop = 1;
    vTaskPrioritySet(NULL, PRIO_CTRL);
    wait_done(2);
    uint32_t a = spin[0], b = spin[1];
    uint32_t lo = a < b ? a : b, hi_ = a < b ? b : a;
    snprintf(d, sizeof d, "20 ticks: %lu / %lu iterations", (unsigned long)a, (unsigned long)b);
    check("slice", lo > 0 && lo * 3 > hi_, d);  /* both ran, roughly evenly */
}

/* ---------------------------------------------------------------- mutex */
#define NM 500
static SemaphoreHandle_t mtx;
static volatile uint32_t shared;

static void incrementer(void *arg)
{
    for (int i = 0; i < NM; i++) {
        xSemaphoreTake(mtx, portMAX_DELAY);
        uint32_t v = shared;
        if ((i & 15) == 0)
            taskYIELD();                         /* force interleaving inside the critical region */
        shared = v + 1;
        xSemaphoreGive(mtx);
    }
    xTaskNotifyGive(ctrl);
    vTaskDelete(NULL);
}

static void test_mutex(void)
{
    char d[64];
    mtx = xSemaphoreCreateMutex();
    xTaskCreate(incrementer, "inc0", STACK, NULL, 1, NULL);
    xTaskCreate(incrementer, "inc1", STACK, NULL, 1, NULL);
    wait_done(2);
    vSemaphoreDelete(mtx);
    snprintf(d, sizeof d, "counter %lu (expected %d)", (unsigned long)shared, 2 * NM);
    check("mutex", shared == 2 * NM, d);
}

/* ---------------------------------------------------------------- controller */
static void controller(void *arg)
{
    uint64_t c0 = platform_cycles();
    test_tick();
    test_queue();
    test_timer();
    test_preempt();
    test_slice();
    test_mutex();
    vTaskDelay(2);   /* let the idle task free the deleted tasks' memory */
    platform_printf("info heap free %lu of %lu bytes, minimum ever %lu\n",
                    (unsigned long)xPortGetFreeHeapSize(), (unsigned long)configTOTAL_HEAP_SIZE,
                    (unsigned long)xPortGetMinimumEverFreeHeapSize());
    platform_printf("info controller stack high-water mark %lu words of %lu\n",
                    (unsigned long)uxTaskGetStackHighWaterMark(NULL), (unsigned long)STACK);
    platform_printf("info total %lu cycles, %lu ticks\n", (unsigned long)(platform_cycles() - c0),
                    (unsigned long)xTaskGetTickCount());
    platform_printf("result %s\n", failures ? "FAIL" : "PASS");
    platform_exit(failures ? 1 : 0);
}

int main(void)
{
    platform_printf("FreeRTOS %s on %s, tick %lu Hz = %lu cycles\n", tskKERNEL_VERSION_NUMBER, PLATFORM_NAME,
                    (unsigned long)configTICK_RATE_HZ, (unsigned long)CYCLES_PER_TICK);
    xTaskCreate(controller, "ctrl", STACK, NULL, PRIO_CTRL, &ctrl);
    vTaskStartScheduler();
    platform_printf("FATAL scheduler returned\n");
    platform_exit(7);
}
