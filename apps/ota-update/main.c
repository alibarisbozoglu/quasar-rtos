/* ota-update: one over-the-air update cycle on the Ibex demo system (model demo-pmp: UART, reset controller).
 *
 * At start it reports what the boot agent did with the last update (staging state), then:
 *   - update installed:  "update installed, running svn N", result PASS
 *   - update rejected:   "update rejected (reason R), still running svn N", result REJECTED
 *   - nothing staged:    "ota ready", then receive an update over the UART:
 *       header (lib/ota/ota_format.h ota_stream_hdr_t), package, image  -> staging region
 *       check sizes and CRC32, mark the update pending, reset into the boot agent (platform_reset)
 * The boot agent then checks the staged update and installs or rejects it (lib/boot-agent/agent.c).
 * Host side: tools/ota-send/send_update.py writes the stream into the simulated UART (scripts/run_ota.sh).
 */
#include <stdint.h>
#include <string.h>
#include "FreeRTOS.h"
#include "task.h"
#include "platform.h"
#include "ota_format.h"

extern uint8_t platform_package[];

/* demo system UART (third_party/ibex-demo-system sw/c/common/uart.h) */
#define UART_RX     (*(volatile uint32_t *)0x80001000)
#define UART_STATUS (*(volatile uint32_t *)0x80001008)
#define UART_RX_EMPTY 1u

static uint32_t crc32_update(uint32_t crc, const uint8_t *p, uint32_t n)
{
    crc = ~crc;
    while (n--) {
        crc ^= *p++;
        for (int k = 0; k < 8; k++)
            crc = (crc >> 1) ^ (0xEDB88320u & -(crc & 1u));
    }
    return ~crc;
}

/* n bytes from the UART; polls once per tick when the FIFO is empty (128-byte FIFO, ~11 bytes per tick at
 * 115,200 baud and 50 MHz) */
static void uart_read(uint8_t *dst, uint32_t n)
{
    while (n) {
        if (UART_STATUS & UART_RX_EMPTY) {
            vTaskDelay(1);
            continue;
        }
        *dst++ = (uint8_t)UART_RX;
        n--;
    }
}

static void finish(const char *result, int code)
{
    platform_printf("result %s\n", result);
    platform_exit(code);
}

static void receiver(void *arg)
{
    uint32_t cap;
    ota_staging_t *st = platform_staging(&cap);
    const ota_package_t *active = (const ota_package_t *)platform_package;
    uint32_t svn = active->manifest.svn;

    if (!st)
        finish("FAIL (no staging region on this platform)", 2);
    platform_printf("ota-update: image built as svn %d, manifest svn %lu\n", OTA_BUILD_SVN, (unsigned long)svn);
    if (st->magic == OTA_STAGING_MAGIC && st->state == OTA_STAGE_INSTALLED) {
        platform_printf("ota-update: update installed, running svn %lu (image %lu bytes)\n",
                        (unsigned long)svn, (unsigned long)active->manifest.image_size);
        st->magic = 0;
        if (OTA_BUILD_SVN != (int)svn)
            finish("FAIL (the running image is not the one the manifest names)", 8);
        finish("PASS", 0);
    }
    if (st->magic == OTA_STAGING_MAGIC && st->state == OTA_STAGE_REJECTED) {
        platform_printf("ota-update: update rejected (reason %lu), still running svn %lu\n",
                        (unsigned long)st->reason, (unsigned long)svn);
        st->magic = 0;
        finish("REJECTED", 3);
    }

    platform_printf("ota-update: running svn %lu, staging %lu bytes at %p\n", (unsigned long)svn,
                    (unsigned long)cap, (void *)st);
    st->magic = 0;
    platform_printf("ota ready\n");

    ota_stream_hdr_t h;
    uart_read((uint8_t *)&h, sizeof h);
    if (h.magic != OTA_STREAM_MAGIC || h.package_size != sizeof(ota_package_t) || h.image_size == 0 ||
        sizeof *st + h.image_size > cap) {
        platform_printf("ota-update: bad header magic 0x%08lx package %lu image %lu\n", (unsigned long)h.magic,
                        (unsigned long)h.package_size, (unsigned long)h.image_size);
        finish("FAIL (header)", 4);
    }
    platform_printf("ota-update: receiving package %lu + image %lu bytes\n", (unsigned long)h.package_size,
                    (unsigned long)h.image_size);
    uint64_t c0 = platform_cycles();
    uart_read((uint8_t *)&st->package, h.package_size);
    uint8_t *img = (uint8_t *)(st + 1);
    for (uint32_t done = 0; done < h.image_size;) {
        uint32_t n = h.image_size - done < 4096 ? h.image_size - done : 4096;
        uart_read(img + done, n);
        done += n;
        platform_printf("ota-update: %lu of %lu image bytes\n", (unsigned long)done, (unsigned long)h.image_size);
    }
    uint32_t crc = crc32_update(0, (const uint8_t *)&st->package, h.package_size);
    crc = crc32_update(crc, img, h.image_size);
    platform_printf("ota-update: received in %lu cycles, crc32 0x%08lx (%s)\n",
                    (unsigned long)(platform_cycles() - c0), (unsigned long)crc, crc == h.crc32 ? "ok" : "MISMATCH");
    if (crc != h.crc32)
        finish("FAIL (crc)", 5);

    st->image_size = h.image_size;
    st->reason = 0;
    st->state = OTA_STAGE_PENDING;
    st->magic = OTA_STAGING_MAGIC;
    platform_printf("ota-update: update staged (svn %lu), resetting into the boot agent\n",
                    (unsigned long)st->package.manifest.svn);
#ifdef OTA_ATTACK
    /* a compromised application: the active package is not protected, so it can claim to be version 0 */
    ((ota_package_t *)platform_package)->manifest.svn = 0;
    platform_printf("ota-update: ATTACK active manifest svn set to 0\n");
#endif
    platform_reset();
    finish("FAIL (no reset controller: use the demo-pmp model)", 6);
}

int main(void)
{
    xTaskCreate(receiver, "ota", 1024, NULL, 2, NULL);
    vTaskStartScheduler();
    platform_exit(7);
}
