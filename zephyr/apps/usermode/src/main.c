/* Zephyr user mode on Ibex: does PMP isolate user threads, and how many PMP entries does it take?
 * Each case runs in its own user thread (U-mode) whose memory domain holds partition A. Accesses outside the
 * thread's own stack and partition must fault, and only that thread may be killed.
 * Behind the update agent (CONFIG_QUASAR_BOOT_AGENT) also: are the agent's regions closed to user threads and to the kernel? */
#include <zephyr/kernel.h>
#include <zephyr/app_memory/app_memdomain.h>
#include <zephyr/arch/riscv/csr.h>
#include <zephyr/devicetree.h>
#include <zephyr/sys/sys_io.h>
#include <zephyr/version.h>

#define STACK 1024

K_APPMEM_PARTITION_DEFINE(part_a);
K_APPMEM_PARTITION_DEFINE(part_b);
K_APP_DMEM(part_a) volatile uint32_t var_a = 1;
K_APP_DMEM(part_a) volatile uint32_t reached;      /* set by the thread after its access */
K_APP_DMEM(part_b) volatile uint32_t var_b = 2;
static volatile uint32_t kernel_var = 3;

static K_THREAD_STACK_DEFINE(stack, STACK);
static struct k_thread thread;
static struct k_mem_domain domain;
static K_SEM_DEFINE(sem, 0, 1);
static volatile uint32_t fault_cause;
static int failures;

enum op { OWN, SYSCALL, RD_KERNEL, WR_KERNEL, WR_B, WR_CODE, RD_UART, EXEC_STACK, CSR,
	  RD_SECRET, WR_SECRET, RD_ANCHOR, WR_ANCHOR, WR_AGENT_CODE };

/* the update agent's regions, zephyr/link-agent.ld */
#define AGENT_ANCHOR 0x00126000
#define AGENT_CODE   0x00128000
#define AGENT_SECRET 0x00130000
#define MEM32(a)     (*(volatile uint32_t *)(uintptr_t)(a))
static bool user_mode = true;

/* called by the kernel when a thread faults; returning kills only that thread */
void k_sys_fatal_error_handler(unsigned int reason, const struct arch_esf *esf)
{
	fault_cause = csr_read(mcause) & 0x1f;
	if (k_current_get() != &thread) {
		printk("FATAL outside the test thread, mcause %u\n", fault_cause);
		k_fatal_halt(reason);
	}
}

static void user(void *op, void *b, void *c)
{
	if (k_is_user_context() != (bool)(uintptr_t)b) {
		return;
	}
	switch ((enum op)(uintptr_t)op) {
	case OWN:        var_a++; break;
	case SYSCALL:    k_sem_give(&sem); break;
	case RD_KERNEL:  (void)kernel_var; break;
	case WR_KERNEL:  kernel_var = 0; break;
	case WR_B:       var_b = 0; break;
	case WR_CODE:    *(volatile uint32_t *)(uintptr_t)user = 0; break;
	case RD_UART:    (void)*(volatile uint32_t *)DT_REG_ADDR(DT_NODELABEL(uart0)); break;
	case EXEC_STACK: {
		volatile uint32_t ret = 0x00008067;            /* ret */

		__asm__ volatile("fence.i");
		((void (*)(void))(uintptr_t)&ret)();
		break;
	}
	case CSR:        (void)csr_read(mstatus); break;
	case RD_SECRET:  (void)MEM32(AGENT_SECRET); break;
	case WR_SECRET:  MEM32(AGENT_SECRET) = 0; break;
	case RD_ANCHOR:  (void)MEM32(AGENT_ANCHOR); break;
	case WR_ANCHOR:  MEM32(AGENT_ANCHOR + 8) = 0; break;       /* the minimum version */
	case WR_AGENT_CODE: MEM32(AGENT_CODE) = 0; break;
	}
	reached = 1;
}

static void run(const char *name, enum op op, uint32_t want_cause)
{
	reached = 0;
	fault_cause = 0;
	k_thread_create(&thread, stack, STACK, user, (void *)op, (void *)(uintptr_t)user_mode, NULL, 5,
			user_mode ? K_USER : 0, K_FOREVER);
	if (user_mode) {
		k_mem_domain_add_thread(&domain, &thread);
		k_object_access_grant(&sem, &thread);
	}
	k_thread_start(&thread);
	k_thread_join(&thread, K_FOREVER);

	bool ok = want_cause ? (!reached && fault_cause == want_cause) : (reached && !fault_cause);

	printk("check %-22s %s  %s, mcause %u\n", name, ok ? "ok  " : "FAIL",
	       reached ? "allowed" : "stopped", fault_cause);
	failures += !ok;
}

int main(void)
{
	struct k_mem_partition *parts[] = { &part_a };

	printk("Zephyr %s user mode, %d PMP regions, data execution prevention %s, stack guard %s\n",
	       KERNEL_VERSION_STRING, CONFIG_PMP_SLOTS,
	       IS_ENABLED(CONFIG_PMP_DATA_EXECUTION_PREVENTION) ? "on" : "off",
	       IS_ENABLED(CONFIG_PMP_STACK_GUARD) ? "on" : "off");
	printk("info domain init %d\n", k_mem_domain_init(&domain, 1, parts));
	run("own partition", OWN, 0);
	run("system call", SYSCALL, 0);
	run("read kernel data", RD_KERNEL, 5);
	run("write kernel data", WR_KERNEL, 7);
	run("write other partition", WR_B, 7);
	run("write code", WR_CODE, 7);
	run("read UART register", RD_UART, 5);
	run("execute own stack", EXEC_STACK, 1);
	run("read machine CSR", CSR, 2);
	failures += !(var_a == 2 && var_b == 2 && kernel_var == 3 && k_sem_take(&sem, K_NO_WAIT) == 0);
	printk("info values after the test: a %u b %u kernel %u\n", var_a, var_b, kernel_var);

	/* entries: code/read-only (all modes) + user stack + partitions; with data execution prevention 2 more at
	 * the end (kernel-wide no-execute, user blocker) */
	int user_entries = thread.arch.u_mode_pmp_end_index;
	int dep = IS_ENABLED(CONFIG_PMP_DATA_EXECUTION_PREVENTION) ? 2 : 0;

	printk("info PMP entries used in user mode: %d + %d of %d; partitions possible per domain: %d\n",
	       user_entries, dep, CONFIG_PMP_SLOTS, arch_mem_domain_max_partitions_get());
	if (IS_ENABLED(CONFIG_QUASAR_BOOT_AGENT)) {
		for (int kernel = 0; kernel < 2; kernel++) {
			user_mode = !kernel;
			printk("info update agent's regions, from a %s thread\n", kernel ? "kernel" : "user");
			run("read agent secret", RD_SECRET, 5);
			run("write agent secret", WR_SECRET, 7);
			run("read anchor", RD_ANCHOR, 0);
			run("write anchor", WR_ANCHOR, 7);
			run("write agent code", WR_AGENT_CODE, 7);
		}
		/* the kernel tries to switch off entries 0-2 */
		uint32_t cfg = csr_read(pmpcfg0);

		csr_write(pmpcfg0, cfg & 0xff000000);
		bool held = csr_read(pmpcfg0) == cfg;

		printk("check %-22s %s  pmpcfg0 0x%08x %s\n", "kernel clears the lock", held ? "ok  " : "FAIL", cfg,
		       held ? "unchanged" : "CHANGED");
		failures += !held;
	}
	printk("result %s\nexit %d\n", failures ? "FAIL" : "PASS", failures ? 1 : 0);
	k_busy_wait(13000);                                /* let the UART FIFO empty */
	sys_write32(1, DT_REG_ADDR(DT_NODELABEL(sim_ctrl)) + 8);
	k_sleep(K_FOREVER);
	return 0;
}
