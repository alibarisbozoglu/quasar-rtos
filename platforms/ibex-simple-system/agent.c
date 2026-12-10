/* Boot agent: checks the update package before anything of the application runs (T1.2 REQ-OTA-AUTH-01..05).
 *
 * Called by agent_start.S on the agent's own stack, before the application image has run (the only
 * application instruction executed so far is the reset vector's jump here). Checks, in order:
 *   1. anchor     magic, format and algorithm of the trust anchor
 *   2. manifest   magic, format, algorithm; image address and size equal the image in RAM
 *   3. key        SHAKE256-256 of the package's public key equals the anchor's key hash   (KEY-02)
 *   4. version    manifest security version >= the anchor's minimum                    (rollback)
 *   5. digest     SHAKE256-512 of the image in RAM equals the manifest digest          (AUTH-02/03/05)
 *   6. signature  ML-DSA verification of the manifest under OTA_CONTEXT                (AUTH-01/02)
 * Any failure: "agent REJECT <reason>" and the simulation stops (a device would enter recovery). Success:
 * prints the cycles of each step and the agent's peak stack, then returns; agent_start.S wipes the stack,
 * locks PMP and starts the image.
 *
 * Everything here is in the agent regions (link.ld): code in agent_text, data and stack in agent. It calls
 * only the agent's own code (the ML-DSA library and lib/mldsa-lowmem), checked at link time (platform.mk).
 * Not done here (yet): fault-attack hardening of the decisions (REQ-OTA-PHY-01), a persistent version counter,
 * decryption (CONF-01, a MAY), A/B slots and recovery.
 */
#include <stdint.h>
#include <stddef.h>
#include "params.h"
#include "fips202.h"
#include "ota_format.h"
#include "mldsa_verify_lowmem.h"

#define SIM_CTRL_OUT  (*(volatile uint32_t *)0x20000)
#define SIM_CTRL_CTRL (*(volatile uint32_t *)0x20008)
#define STACK_PAINT   0xA5A5A5A5u

/* ---------------------------------------------------------------- regions (agent_regions.c) */
extern const uint32_t platform_anchor[];
extern const uint8_t platform_package[];

extern char _image_start[], _image_end[], _agent_stack_bottom[], _agent_stack_top[];
extern char _agent_text_start[], _agent_text_end[];

/* ---------------------------------------------------------------- output (own, no libc) */
static void put_s(const char *s)
{
    while (*s)
        SIM_CTRL_OUT = (uint8_t)*s++;
}

static void put_u(uint32_t v)
{
    char b[11];
    int i = 10;
    b[i] = 0;
    do {
        b[--i] = (char)('0' + v % 10);
        v /= 10;
    } while (v);
    put_s(&b[i]);
}

static void put_x(uint32_t v)
{
    char b[9];
    for (int i = 7; i >= 0; i--, v >>= 4)
        b[i] = "0123456789abcdef"[v & 15];
    b[8] = 0;
    put_s(b);
}

static uint32_t cycles(void)
{
    uint32_t v;
    __asm volatile("csrr %0, mcycle" : "=r"(v));
    return v;
}

static void stop(void)
{
    SIM_CTRL_CTRL = 1;
    for (;;)
        __asm volatile("wfi");
}

static void reject(enum ota_reject why, const char *what)
{
    put_s("agent REJECT ");
    put_s(what);
    put_s(" (reason ");
    put_u(why);
    put_s(")\n");
    stop();
}

/* called by agent_start.S on any exception while the agent runs */
void agent_trap_report(void)
{
    uint32_t c, e, t;
    __asm volatile("csrr %0, mcause" : "=r"(c));
    __asm volatile("csrr %0, mepc" : "=r"(e));
    __asm volatile("csrr %0, mtval" : "=r"(t));
    put_s("agent TRAP mcause=");
    put_u(c);
    put_s(" mepc=0x");
    put_x(e);
    put_s(" mtval=0x");
    put_x(t);
    put_s("\n");
}

static int equal(const uint8_t *a, const uint8_t *b, unsigned n)
{
    uint8_t d = 0;
    for (unsigned i = 0; i < n; i++)
        d |= a[i] ^ b[i];
    return d == 0;
}

/* ---------------------------------------------------------------- the checks */
int agent_main(void)
{
    const ota_anchor_t *anchor = (const ota_anchor_t *)platform_anchor;
    const ota_package_t *pkg = (const ota_package_t *)platform_package;
    const ota_manifest_t *m = &pkg->manifest;
    const uint8_t *image = (const uint8_t *)_image_start;
    uint32_t image_size = (uint32_t)(_image_end - _image_start);
    uint8_t h[OTA_DIGEST_BYTES];
    uint32_t c0, c_key, c_digest, c_sig, t0 = cycles();

    if (anchor->magic != OTA_ANCHOR_MAGIC || anchor->format != OTA_FORMAT || anchor->alg != OTA_ALG)
        reject(OTA_BAD_ANCHOR, "anchor");
    if (m->magic != OTA_MANIFEST_MAGIC || m->format != OTA_FORMAT || m->alg != OTA_ALG ||
        m->image_addr != (uint32_t)(uintptr_t)_image_start || m->image_size != image_size)
        reject(OTA_BAD_MANIFEST, "manifest");

    c0 = cycles();
    shake256(h, OTA_PK_HASH_BYTES, pkg->pk, CRYPTO_PUBLICKEYBYTES);
    c_key = cycles() - c0;
    if (!equal(h, anchor->pk_hash, OTA_PK_HASH_BYTES))
        reject(OTA_KEY_MISMATCH, "public key does not match the anchor");

    if (m->svn < anchor->min_svn)
        reject(OTA_ROLLBACK, "security version below the anchor minimum");

    c0 = cycles();
    shake256(h, OTA_DIGEST_BYTES, image, image_size);
    c_digest = cycles() - c0;
    if (!equal(h, m->digest, OTA_DIGEST_BYTES))
        reject(OTA_DIGEST_MISMATCH, "image digest does not match the manifest");

    c0 = cycles();
    int r = mldsa_verify_lowmem(pkg->sig, CRYPTO_BYTES, (const uint8_t *)m, sizeof *m,
                                (const uint8_t *)OTA_CONTEXT, sizeof OTA_CONTEXT - 1, pkg->pk);
    c_sig = cycles() - c0;
    if (r != 0)
        reject(OTA_BAD_SIGNATURE, "ML-DSA signature");

    uint32_t total = cycles() - t0;

    /* peak stack: the lowest word that is no longer the paint pattern */
    const uint32_t *p = (const uint32_t *)_agent_stack_bottom;
    while (p < (const uint32_t *)_agent_stack_top && *p == STACK_PAINT)
        p++;
    uint32_t stack_peak = (uint32_t)(_agent_stack_top - (const char *)p);
    uint32_t stack_size = (uint32_t)(_agent_stack_top - _agent_stack_bottom);

    put_s("agent ML-DSA-");
    put_u(OTA_ALG);
    put_s(" package accepted: svn ");
    put_u(m->svn);
    put_s(", image ");
    put_u(image_size);
    put_s(" bytes\n");
    put_s("agent cycles key_hash ");
    put_u(c_key);
    put_s(" image_digest ");
    put_u(c_digest);
    put_s(" mldsa_verify ");
    put_u(c_sig);
    put_s(" total ");
    put_u(total);
    put_s("\n");
    put_s("agent memory stack_peak ");
    put_u(stack_peak);
    put_s(" of ");
    put_u(stack_size);
    put_s(" bytes, code+const ");
    put_u((uint32_t)(_agent_text_end - _agent_text_start));
    put_s(" bytes, package ");
    put_u((uint32_t)sizeof(ota_package_t));
    put_s(" bytes\n");
    return 0;
}
