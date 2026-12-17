/* mldsa-verify: the boot agent's low-memory ML-DSA verify against the pq-crystals reference, on the same core,
 * the same public key and signature (the update package the agent just accepted) and the same message.
 *
 * Each verify runs in its own fresh FreeRTOS task. FreeRTOS fills task stacks with a known pattern
 * (configCHECK_FOR_STACK_OVERFLOW 2), so stack size minus uxTaskGetStackHighWaterMark is the peak stack of
 * that task, i.e. of the verify plus a small task frame. Per verify: cycles (mcycle), peak stack, result for
 * the valid signature and for one with a flipped bit (must be rejected).
 *
 * The low-memory verify and the shared ML-DSA code (poly, NTT, Keccak) are in the agent code region, which
 * stays executable (R X) after the lock; they use no writable globals, so the application can call them.
 * The reference sign.c / polyvec.c / packing.c are compiled into the image (ref_*.c wrappers).
 */
#include <stdint.h>
#include <string.h>
#include "FreeRTOS.h"
#include "task.h"
#include "platform.h"
#include "params.h"
#include "sign.h"
#include "ota_format.h"
#include "mldsa_verify_lowmem.h"

extern uint8_t platform_package[];

/* sign.c refers to randombytes (key generation, signing); never called here */
void randombytes(uint8_t *out, size_t outlen) { (void)out; (void)outlen; platform_exit(9); }

#define STACK_WORDS ((DILITHIUM_MODE == 5 ? 96 : 80) * 1024 / 4)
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
    if (j->lowmem)
        j->result = mldsa_verify_lowmem(j->sig, CRYPTO_BYTES, (const uint8_t *)&pkg->manifest, sizeof pkg->manifest,
                                        ctx, sizeof OTA_CONTEXT - 1, pkg->pk);
    else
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
    for (int lowmem = 0; lowmem < 2; lowmem++) {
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
    xTaskCreate(controller, "ctrl", 1024, NULL, 2, &ctrl);
    vTaskStartScheduler();
    platform_exit(7);
}
