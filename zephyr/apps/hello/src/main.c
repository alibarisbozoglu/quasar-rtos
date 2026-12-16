/* Zephyr on Ibex: the same six kernel checks as apps/hello (FreeRTOS), with the same output format.
 *   tick     50 ticks take 50 ms of mcycle (kernel clock against the cycle counter)
 *   queue    20 values through a message queue, complete and in order
 *   timer    a one-shot k_timer fires after its period
 *   preempt  waking a higher-priority thread switches to it before the call returns
 *   slice    two equal-priority threads that never block share the CPU (time slicing)
 *   mutex    two threads increment a shared counter with a forced switch inside the lock; no update is lost
 * Also printed: cycles per semaphore round trip (2 context switches) and the main stack's unused bytes. */
#include <zephyr/kernel.h>
#include <zephyr/arch/riscv/csr.h>
#include <zephyr/devicetree.h>
#include <zephyr/sys/sys_io.h>
#include <zephyr/version.h>

#define STACK            1024
#define PRIO_MAIN        CONFIG_MAIN_THREAD_PRIORITY      /* smaller number = higher priority */
#define CYCLES_PER_TICK  (CONFIG_SYS_CLOCK_HW_CYCLES_PER_SEC / CONFIG_SYS_CLOCK_TICKS_PER_SEC)

static K_THREAD_STACK_ARRAY_DEFINE(stacks, 2, STACK);
static struct k_thread threads[2];
static int failures;

static void check(const char *name, bool ok, const char *detail)
{
	printk("check %-8s %s  %s\n", name, ok ? "ok  " : "FAIL", detail);
	failures += !ok;
}

static void start(int i, k_thread_entry_t f, void *arg, int prio)
{
	k_thread_create(&threads[i], stacks[i], STACK, f, arg, NULL, NULL, prio, 0, K_NO_WAIT);
}

static void join_both(void)
{
	k_thread_join(&threads[0], K_FOREVER);
	k_thread_join(&threads[1], K_FOREVER);
}

static uint32_t cycles(void) { return csr_read(mcycle); }
static uint32_t instret(void) { return csr_read(minstret); }

/* ---------------------------------------------------------------- tick */
static volatile bool awake_stop;

static void keep_awake(void *a, void *b, void *c)
{
	while (!awake_stop) {
	}
}

static uint32_t sleep_50(int64_t *ticks)
{
	k_sleep(K_TICKS(1));                           /* align to a tick edge */
	int64_t t0 = k_uptime_ticks();
	uint32_t c0 = cycles();

	k_sleep(K_TIMEOUT_ABS_TICKS(t0 + 50));
	uint32_t dc = cycles() - c0;

	*ticks = k_uptime_ticks() - t0;
	return dc;
}

static void test_tick(void)
{
	char d[80];
	int64_t dt, dt_idle;
	uint32_t expect = 50 * CYCLES_PER_TICK, tol = CYCLES_PER_TICK / 10;

	/* Zephyr's idle thread executes wfi, and Ibex stops its clock and with it mcycle while asleep. So a
	 * lower-priority thread keeps the core awake for the check; the idle case is printed for information. */
	uint32_t idle = sleep_50(&dt_idle);

	start(0, keep_awake, NULL, PRIO_MAIN + 1);
	uint32_t dc = sleep_50(&dt);

	awake_stop = true;
	k_thread_join(&threads[0], K_FOREVER);
	snprintk(d, sizeof(d), "50 ticks = %d ticks, %u cycles (expected %u)", (int)dt, dc, expect);
	check("tick", dt == 50 && dc + tol >= expect && dc <= expect + tol, d);
	printk("info idle: core clock on for %u cycles of %d idle ticks, asleep for the rest\n", idle,
	       (int)dt_idle);
}

/* ---------------------------------------------------------------- queue */
#define NQ 20
K_MSGQ_DEFINE(q, sizeof(uint32_t), 4, 4);
static int q_errors, q_received;

static void producer(void *a, void *b, void *c)
{
	for (uint32_t i = 0; i < NQ; i++) {
		k_msgq_put(&q, &i, K_FOREVER);
		k_sleep(K_TICKS(1));
	}
}

static void consumer(void *a, void *b, void *c)
{
	uint32_t v;

	for (uint32_t i = 0; i < NQ; i++) {
		if (k_msgq_get(&q, &v, K_MSEC(100)) != 0 || v != i) {
			q_errors++;
		} else {
			q_received++;
		}
	}
}

static void test_queue(void)
{
	char d[48];

	start(0, consumer, NULL, PRIO_MAIN + 1);
	start(1, producer, NULL, PRIO_MAIN + 1);
	join_both();
	snprintk(d, sizeof(d), "%d of %d values in order", q_received, NQ);
	check("queue", q_errors == 0 && q_received == NQ, d);
}

/* ---------------------------------------------------------------- timer */
static K_SEM_DEFINE(timer_sem, 0, 1);
static int64_t timer_fired_at;

static void timer_cb(struct k_timer *t)
{
	timer_fired_at = k_uptime_ticks();
	k_sem_give(&timer_sem);
}
K_TIMER_DEFINE(oneshot, timer_cb, NULL);

static void test_timer(void)
{
	char d[48];
	int64_t t0 = k_uptime_ticks();

	k_timer_start(&oneshot, K_TICKS(7), K_NO_WAIT);
	bool got = k_sem_take(&timer_sem, K_TICKS(50)) == 0;
	int dt = (int)(timer_fired_at - t0);
	bool again = k_sem_take(&timer_sem, K_TICKS(20)) == 0;      /* one-shot: must not fire twice */

	snprintk(d, sizeof(d), "fired after %d ticks (period 7)%s", dt, again ? ", and AGAIN" : "");
	check("timer", got && !again && (dt == 7 || dt == 8), d);
}

/* ---------------------------------------------------------------- preempt + round trip */
#define NRT 1000
static K_SEM_DEFINE(to_high, 0, 1);
static K_SEM_DEFINE(to_main, 0, 1);
static volatile int high_ran;

static void high_thread(void *a, void *b, void *c)
{
	for (int i = 0; i < NRT + 1; i++) {
		k_sem_take(&to_high, K_FOREVER);
		high_ran++;
		k_sem_give(&to_main);
	}
}

static void test_preempt(void)
{
	char d[64];

	start(0, high_thread, NULL, PRIO_MAIN - 1);
	int before = high_ran;

	k_sem_give(&to_high);
	int ran = high_ran - before;

	k_sem_take(&to_main, K_FOREVER);
	snprintk(d, sizeof(d), "higher-priority thread ran %s the give returned", ran ? "before" : "AFTER");
	check("preempt", ran == 1, d);

	/* main -> high -> main: 2 context switches per round trip */
	uint32_t c0 = cycles(), i0 = instret();

	for (int i = 0; i < NRT; i++) {
		k_sem_give(&to_high);
		k_sem_take(&to_main, K_FOREVER);
	}
	uint32_t dc = cycles() - c0, di = instret() - i0;

	k_thread_join(&threads[0], K_FOREVER);
	printk("bench sem_round_trip cycles %u instret %u  (per round trip, %d runs, 2 switches)\n",
	       dc / NRT, di / NRT, NRT);
}

/* ---------------------------------------------------------------- slice */
static volatile uint32_t spin[2];
static volatile bool spin_stop;

static void spinner(void *id, void *b, void *c)
{
	while (!spin_stop) {
		spin[(uintptr_t)id]++;
	}
}

static void test_slice(void)
{
	char d[64];

	start(0, spinner, (void *)0, PRIO_MAIN + 1);
	start(1, spinner, (void *)1, PRIO_MAIN + 1);
	k_sleep(K_TICKS(20));
	uint32_t a = spin[0], b = spin[1], lo = MIN(a, b), hi = MAX(a, b);

	spin_stop = true;
	join_both();
	snprintk(d, sizeof(d), "20 ticks: %u / %u iterations", a, b);
	check("slice", lo > 0 && lo * 3 > hi, d);
}

/* ---------------------------------------------------------------- mutex */
#define NM 500
static K_MUTEX_DEFINE(mtx);
static volatile uint32_t shared;

static void incrementer(void *a, void *b, void *c)
{
	for (int i = 0; i < NM; i++) {
		k_mutex_lock(&mtx, K_FOREVER);
		uint32_t v = shared;

		if ((i & 15) == 0) {
			k_yield();                       /* force a switch inside the lock */
		}
		shared = v + 1;
		k_mutex_unlock(&mtx);
	}
}

static void test_mutex(void)
{
	char d[48];

	start(0, incrementer, NULL, PRIO_MAIN + 1);
	start(1, incrementer, NULL, PRIO_MAIN + 1);
	join_both();
	snprintk(d, sizeof(d), "counter %u (expected %d)", shared, 2 * NM);
	check("mutex", shared == 2 * NM, d);
}

/* ---------------------------------------------------------------- end of the run */
static void finish(int code)
{
	printk("exit %d\n", code);
	/* let the UART empty its 128-byte FIFO: about 11.2 ms at 115,200 baud */
	k_busy_wait(13000);
#if DT_HAS_COMPAT_STATUS_OKAY(lowrisc_ibex_sim_ctrl)
	sys_write32(1, DT_REG_ADDR(DT_COMPAT_GET_ANY_STATUS_OKAY(lowrisc_ibex_sim_ctrl)) + 8);
#endif
	k_sleep(K_FOREVER);
}

int main(void)
{
	size_t unused = 0;

	printk("Zephyr %s on %s, tick %d Hz = %d cycles\n", KERNEL_VERSION_STRING, CONFIG_BOARD,
	       CONFIG_SYS_CLOCK_TICKS_PER_SEC, CYCLES_PER_TICK);
	test_tick();
	test_queue();
	test_timer();
	test_preempt();
	test_slice();
	test_mutex();
	k_thread_stack_space_get(k_current_get(), &unused);
	printk("info main stack unused %u of %d bytes\n", (unsigned int)unused, CONFIG_MAIN_STACK_SIZE);
	printk("result %s\n", failures ? "FAIL" : "PASS");
	finish(failures ? 1 : 0);
	return 0;
}
