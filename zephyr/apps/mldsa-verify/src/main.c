/* ML-DSA verify (pq-crystals reference, or lib/mldsa-lowmem with -DMLDSA_VERIFY=lowmem) on Zephyr, in a kernel thread and, with user.conf, in a user thread that
 * PMP confines to its own stack and one partition. Per case: cycles from starting the thread until it has ended
 * (main waits), peak stack, and the result for the valid signature and for one with a flipped bit. */
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/app_memory/app_memdomain.h>
#include <zephyr/arch/riscv/csr.h>
#include <zephyr/devicetree.h>
#include <zephyr/sys/sys_io.h>
#include <zephyr/version.h>
#include "verify.h"

#ifdef VERIFY_LOWMEM
#define STACK (16 * 1024)
#else
#define STACK ((DILITHIUM_MODE == 2 ? 40 : DILITHIUM_MODE == 3 ? 62 : 96) * 1024)
#endif

#ifdef CONFIG_USERSPACE
K_APPMEM_PARTITION_DEFINE(part);
#define SHARED_B K_APP_BMEM(part)
static struct k_mem_domain domain;
#else
#define SHARED_B
#endif
SHARED_B static uint8_t sig[VERIFY_SIG_MAX];
SHARED_B static volatile int result;
SHARED_B static volatile bool in_user_mode;

static K_THREAD_STACK_DEFINE(stack, STACK);
static struct k_thread thread;
static int failures;

static void entry(void *a, void *b, void *c)
{
	in_user_mode = k_is_user_context();
	result = verify_run(sig);
}

static void run(bool user, bool tamper, uint32_t *cycles, uint32_t *stack_used)
{
	size_t unused = 0;

	memcpy(sig, verify_package_sig(), verify_sig_bytes);
	if (tamper) {
		sig[100] ^= 0x10;
	}
	result = 99;
	k_thread_create(&thread, stack, STACK, entry, NULL, NULL, NULL, 5, user ? K_USER : 0, K_FOREVER);
#ifdef CONFIG_USERSPACE
	if (user) {
		k_mem_domain_add_thread(&domain, &thread);
	}
#endif
	uint32_t c0 = csr_read(mcycle);

	k_thread_start(&thread);
	k_thread_join(&thread, K_FOREVER);
	*cycles = csr_read(mcycle) - c0;
	k_thread_stack_space_get(&thread, &unused);
	*stack_used = thread.stack_info.size - unused;
}

static void bench(bool user)
{
	uint32_t cyc, cyc_bad, used, used_bad;

	run(user, false, &cyc, &used);
	int ok = result;
	bool mode_ok = in_user_mode == user;

	run(user, true, &cyc_bad, &used_bad);
	printk("bench verify_%s cycles %u stack %u of %u bytes  valid->%d tampered->%d (tampered: %u cycles)\n",
	       user ? "user" : "kernel", cyc, used, (unsigned int)thread.stack_info.size, ok, result, cyc_bad);
	failures += !(ok == 0 && result == -1 && mode_ok);
#ifdef CONFIG_USERSPACE
	if (user) {
		/* Zephyr's own count for this thread; data execution prevention takes the last two slots on top */
		printk("pmp slots %u of %u\n",
		       (unsigned int)thread.arch.u_mode_pmp_end_index +
			       (IS_ENABLED(CONFIG_PMP_DATA_EXECUTION_PREVENTION) ? 2 : 0), CONFIG_PMP_SLOTS);
	}
#endif
}

int main(void)
{
	printk("Zephyr %s, ML-DSA-%u %s verify, package %u bytes\n", KERNEL_VERSION_STRING, verify_alg,
	       verify_name, verify_package_bytes);
	bench(false);
#ifdef CONFIG_USERSPACE
	struct k_mem_partition *parts[] = { &part };

	failures += k_mem_domain_init(&domain, 1, parts) != 0;
	bench(true);
#endif
	printk("result %s\nexit %d\n", failures ? "FAIL" : "PASS", failures ? 1 : 0);
	k_busy_wait(13000);                                /* let the UART FIFO empty */
	sys_write32(1, DT_REG_ADDR(DT_NODELABEL(sim_ctrl)) + 8);
	k_sleep(K_FOREVER);
	return 0;
}
