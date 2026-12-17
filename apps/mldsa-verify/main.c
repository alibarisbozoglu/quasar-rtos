/* mldsa-verify: cycles and peak stack of the pq-crystals reference ML-DSA verify in a FreeRTOS task, on the public key,
 * signature and message of the update package the agent just accepted.
 *
 * Each verify runs in its own fresh FreeRTOS task. FreeRTOS fills task stacks with a known pattern
 * (configCHECK_FOR_STACK_OVERFLOW 2), so stack size minus uxTaskGetStackHighWaterMark is the peak stack of
 * that task, i.e. of the verify plus a small task frame. Per verify: cycles (mcycle), peak stack, result for
 * the valid signature and for one with a flipped bit (must be rejected).
 *
 * The code is the agent's own copy: the agent code region stays executable (R X) after the lock and the verify uses no
 * writable globals. In a MLDSA_VERIFY=lowmem build the agent has our unofficial low-memory verify instead; the reference is then
 * compiled into the image (ref_*.c) and both are measured, or only the reference with REFERENCE_ONLY (demo system).
 */
#include <stdint.h>
#include <string.h>
#include "FreeRTOS.h"
#include "task.h"
#include "platform.h"
#include "params.h"
#include "sign.h"
#include "ota_format.h"
#ifndef AGENT_MLDSA_REF
#include "mldsa_verify_lowmem.h"
#endif
#if defined AGENT_MLDSA_REF || defined REFERENCE_ONLY
#define VERIFIERS 1
#else
#define VERIFIERS 2                               /* reference, low-memory */
#endif

extern uint8_t platform_package[];

#ifndef AGENT_MLDSA_REF
/* sign.c refers to randombytes (key generation, signing); never called here */
void randombytes(uint8_t *out, size_t outlen) { (void)out; (void)outlen; platform_exit(9); }
#endif

/* same stack sizes as zephyr/apps/mldsa-verify, so that the RAM of both can be compared (idle task: app.mk) */
#define STACK_WORDS ((DILITHIUM_MODE == 5 ? 96 : DILITHIUM_MODE == 3 ? 62 : 40) * 1024 / 4)
#define CTRL_WORDS  (2048 / 4)
static TaskHandle_t ctrl;
static int failures;
static uint8_t badsig[CRYPTO_BYTES];

typedef struct {
    int lowmem;
    const uint8_t *sig;
    int result;
    uint32_t cycles, stack_bytes;
} job_t;

static void verify_task(void *arg)
{
    job_t *j = arg;
    const ota_package_t *pkg = (const ota_package_t *)platform_package;
    const uint8_t *ctx = (const uint8_t *)OTA_CONTEXT;
    uint64_t c0 = platform_cycles();
#ifndef AGENT_MLDSA_REF
    if (j->lowmem)
        j->result = mldsa_verify_lowmem(j->sig, CRYPTO_BYTES, (const uint8_t *)&pkg->manifest, sizeof pkg->manifest,
                                        ctx, sizeof OTA_CONTEXT - 1, pkg->pk);
    else
#endif
        j->result = crypto_sign_verify(j->sig, CRYPTO_BYTES, (const uint8_t *)&pkg->manifest, sizeof pkg->manifest,
                                       ctx, sizeof OTA_CONTEXT - 1, pkg->pk);
    j->cycles = (uint32_t)(platform_cycles() - c0);
    j->stack_bytes = (uint32_t)(STACK_WORDS - uxTaskGetStackHighWaterMark(NULL)) * 4;
    xTaskNotifyGive(ctrl);
    vTaskDelete(NULL);
}

static job_t run(int lowmem, const uint8_t *sig)
{
    job_t j = { lowmem, sig, 99, 0, 0 };
    if (xTaskCreate(verify_task, lowmem ? "lowmem" : "ref", STACK_WORDS, &j, 3, NULL) != pdPASS)
        platform_exit(10);
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    vTaskDelay(1);                                   /* idle task frees the deleted task */
    return j;
}

static void controller(void *arg)
{
    const ota_package_t *pkg = (const ota_package_t *)platform_package;
    memcpy(badsig, pkg->sig, CRYPTO_BYTES);
    badsig[100] ^= 0x10;
    platform_printf("ML-DSA-%u verify of the update package (manifest %u bytes, context \"%s\")\n", OTA_ALG,
                    (unsigned)sizeof pkg->manifest, OTA_CONTEXT);
    platform_printf("heap in use without the verify task %lu bytes\n",
                    (unsigned long)(configTOTAL_HEAP_SIZE - xPortGetFreeHeapSize()));
    for (int lowmem = 0; lowmem < VERIFIERS; lowmem++) {
        job_t ok = run(lowmem, pkg->sig), bad = run(lowmem, badsig);
        const char *name = lowmem ? "lowmem" : "reference";
        platform_printf("bench verify_%s cycles %lu stack %lu bytes  valid->%d tampered->%d (tampered: %lu cycles)\n",
                        name, (unsigned long)ok.cycles, (unsigned long)ok.stack_bytes, ok.result, bad.result,
                        (unsigned long)bad.cycles);
        if (ok.result != 0 || bad.result == 0)
            failures++;
    }
    platform_printf("result %s\n", failures ? "FAIL" : "PASS");
    platform_exit(failures ? 1 : 0);
}

int main(void)
{
    xTaskCreate(controller, "ctrl", CTRL_WORDS, NULL, 2, &ctrl);
    vTaskStartScheduler();
    platform_exit(7);
}
