/* Boot agent: checks the update package before anything of the application runs (T1.2 REQ-OTA-AUTH-01..05).
 *
 * Called by agent_start.S on the agent's own stack, before the application image has run (the only
 * application instruction executed so far is the reset vector's jump here). Checks, in order:
 *   1. anchor     magic, format and algorithm of the trust anchor
 *   2. manifest   magic, format, algorithm; image address = the image region, size within it
 *   3. key        SHAKE256-256 of the package's public key equals the anchor's key hash   (KEY-02)
 *   4. version    manifest security version >= the anchor's minimum                    (rollback)
 *   5. digest     SHAKE256-512 of the image in RAM equals the manifest digest          (AUTH-02/03/05)
 *   6. signature  ML-DSA verification of the manifest under OTA_CONTEXT                (AUTH-01/02)
 * Any failure: "agent REJECT <reason>" and the simulation stops (a device would enter recovery). Success:
 * prints the cycles of each step and the agent's peak stack, then returns; agent_start.S wipes the stack,
 * locks PMP and starts the image.
 *
 * Before that, on platforms with a staging region: an update the application received and marked pending is
 * checked the same way (install_staged) and, only if every check passes, copied over the active image and
 * package. A rejected update leaves the active image untouched.
 *
 * Everything here is in the agent regions (link.ld): code in agent_text, data and stack in agent. It calls
 * only the agent's own code (the ML-DSA library, with MLDSA_VERIFY=lowmem lib/mldsa-lowmem, and the platform's agent_console.c),
 * checked at link time (mk/boot-agent.mk).
 * Not done here (yet): fault-attack hardening of the decisions (REQ-OTA-PHY-01), a persistent version counter,
 * decryption (CONF-01, a MAY), A/B slots and recovery.
 */
#include <stdint.h>
#include <stddef.h>
#include "params.h"
#include "fips202.h"
#include "ota_format.h"
#ifdef AGENT_MLDSA_REF
#include "sign.h"                                /* reference verify (agent_mldsa_ref.c), MLDSA_VERIFY=ref */
#else
#include "mldsa_verify_lowmem.h"
#endif

#define STACK_PAINT   0xA5A5A5A5u

/* the platform's output for the agent (platforms/<name>/agent_console.c, part of the agent) */
void agent_console_putc(char c);
void agent_console_stop(void) __attribute__((noreturn));

/* ---------------------------------------------------------------- regions (agent_regions.c) */
extern uint32_t platform_anchor[];                /* min_svn raised to every version that boots */
extern uint8_t platform_package[];                /* written when a staged update is installed */

extern char _image_start[], _image_limit[], _agent_stack_bottom[], _agent_stack_top[];
extern char _staging_start[], _staging_size[];    /* staging region (size 0 on platforms without one) */
extern char _agent_text_start[], _agent_text_end[];

/* ---------------------------------------------------------------- output (own, no libc) */
static void put_s(const char *s)
{
    while (*s)
        agent_console_putc(*s++);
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


static void reject(enum ota_reject why, const char *what)
{
    put_s("agent REJECT ");
    put_s(what);
    put_s(" (reason ");
    put_u(why);
    put_s(")\n");
    agent_console_stop();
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
typedef struct {
    uint32_t key, digest, sig;                    /* cycles per step */
} step_cycles_t;

/* All checks of one package against the anchor and the image bytes it covers. The image must be destined for
 * the image region (manifest address = _image_start, size within the region) and its svn at least min_svn.
 * Returns OTA_OK or the reason it is rejected; nothing is written. */
static enum ota_reject check_package(const ota_anchor_t *anchor, const ota_package_t *pkg,
                                     const uint8_t *image, uint32_t min_svn, step_cycles_t *c)
{
    const ota_manifest_t *m = &pkg->manifest;
    uint8_t h[OTA_DIGEST_BYTES];
    uint32_t c0;

    if (m->magic != OTA_MANIFEST_MAGIC || m->format != OTA_FORMAT || m->alg != OTA_ALG ||
        m->image_addr != (uint32_t)(uintptr_t)_image_start || m->image_size == 0 ||
        m->image_size > (uint32_t)(_image_limit - _image_start))
        return OTA_BAD_MANIFEST;

    c0 = cycles();
    shake256(h, OTA_PK_HASH_BYTES, pkg->pk, CRYPTO_PUBLICKEYBYTES);
    c->key = cycles() - c0;
    if (!equal(h, anchor->pk_hash, OTA_PK_HASH_BYTES))
        return OTA_KEY_MISMATCH;

    if (m->svn < min_svn)
        return OTA_ROLLBACK;

    c0 = cycles();
    shake256(h, OTA_DIGEST_BYTES, image, m->image_size);
    c->digest = cycles() - c0;
    if (!equal(h, m->digest, OTA_DIGEST_BYTES))
        return OTA_DIGEST_MISMATCH;

    c0 = cycles();
#ifdef AGENT_MLDSA_REF
    int r = crypto_sign_verify(pkg->sig, CRYPTO_BYTES, (const uint8_t *)m, sizeof *m,
                               (const uint8_t *)OTA_CONTEXT, sizeof OTA_CONTEXT - 1, pkg->pk);
#else
    int r = mldsa_verify_lowmem(pkg->sig, CRYPTO_BYTES, (const uint8_t *)m, sizeof *m,
                                (const uint8_t *)OTA_CONTEXT, sizeof OTA_CONTEXT - 1, pkg->pk);
#endif
    c->sig = cycles() - c0;
    return r == 0 ? OTA_OK : OTA_BAD_SIGNATURE;
}

static const char *reason_text(enum ota_reject r)
{
    switch (r) {
    case OTA_BAD_ANCHOR:      return "anchor";
    case OTA_BAD_MANIFEST:    return "manifest";
    case OTA_KEY_MISMATCH:    return "public key does not match the anchor";
    case OTA_ROLLBACK:        return "security version too low";
    case OTA_DIGEST_MISMATCH: return "image digest does not match the manifest";
    case OTA_BAD_SIGNATURE:   return "ML-DSA signature";
    default:                  return "?";
    }
}

static void copy(uint8_t *dst, const uint8_t *src, uint32_t n)
{
    for (uint32_t i = 0; i < n; i++)
        dst[i] = src[i];
}

static void put_cycles(const char *what, const step_cycles_t *c, uint32_t total)
{
    put_s(what);
    put_s(" key_hash ");
    put_u(c->key);
    put_s(" image_digest ");
    put_u(c->digest);
    put_s(" mldsa_verify ");
    put_u(c->sig);
    put_s(" total ");
    put_u(total);
    put_s("\n");
}

/* A staged update (platforms with a staging region): all checks on the staged copy first; only if they pass
 * is it copied over the active image and package (REQ-OTA-AUTH-05: nothing is written to the active slot
 * before every check has passed). The minimum version is the anchor's, which agent_main raises to every version it
 * boots; the active manifest's version also counts, but it is not protected and can only raise the minimum. */
static void install_staged(ota_anchor_t *anchor, ota_package_t *active)
{
    ota_staging_t *st = (ota_staging_t *)_staging_start;
    if ((uint32_t)(uintptr_t)_staging_size < sizeof *st || st->magic != OTA_STAGING_MAGIC ||
        st->state != OTA_STAGE_PENDING)
        return;

    const ota_package_t *pkg = &st->package;
    const uint8_t *image = (const uint8_t *)(st + 1);
    uint32_t min_svn = anchor->min_svn;
    if (active->manifest.magic == OTA_MANIFEST_MAGIC && active->manifest.svn > min_svn)
        min_svn = active->manifest.svn;
    step_cycles_t c = { 0, 0, 0 };
    uint32_t t0 = cycles();
    enum ota_reject r;
    if (st->image_size != pkg->manifest.image_size ||
        sizeof *st + st->image_size > (uint32_t)(uintptr_t)_staging_size)
        r = OTA_BAD_MANIFEST;
    else
        r = check_package(anchor, pkg, image, min_svn, &c);
    uint32_t total = cycles() - t0;

    put_s("agent staged update: svn ");
    put_u(pkg->manifest.svn);
    put_s(", image ");
    put_u(st->image_size);
    put_s(" bytes\n");
    put_cycles("agent staged cycles", &c, total);
    if (r != OTA_OK) {
        st->state = OTA_STAGE_REJECTED;
        st->reason = (uint32_t)r;
        put_s("agent staged update REJECT ");
        put_s(reason_text(r));
        put_s(" (reason ");
        put_u(r);
        put_s("): keeping the active image\n");
        return;
    }
    t0 = cycles();
    copy((uint8_t *)_image_start, image, pkg->manifest.image_size);
    copy((uint8_t *)active, (const uint8_t *)pkg, sizeof *pkg);
    st->state = OTA_STAGE_INSTALLED;
    st->reason = 0;
    put_s("agent staged update installed (copy ");
    put_u(cycles() - t0);
    put_s(" cycles)\n");
}

int agent_main(void)
{
    ota_anchor_t *anchor = (ota_anchor_t *)platform_anchor;
    ota_package_t *pkg = (ota_package_t *)platform_package;
    step_cycles_t c = { 0, 0, 0 };

    if (anchor->magic != OTA_ANCHOR_MAGIC || anchor->format != OTA_FORMAT || anchor->alg != OTA_ALG)
        reject(OTA_BAD_ANCHOR, "anchor");

    install_staged(anchor, pkg);

    /* the active image, on every boot (also right after an install: REQ-OTA-AUTH-05 re-verify at boot) */
    uint32_t t0 = cycles();
    enum ota_reject r = check_package(anchor, pkg, (const uint8_t *)_image_start, anchor->min_svn, &c);
    uint32_t total = cycles() - t0;
    if (r != OTA_OK)
        reject(r, reason_text(r));

    /* Raise the anchor's minimum to the version that is about to run, on every boot and not only after an install:
     * the active manifest is not protected, so the application could lower its version there and then stage an older
     * signed image, or write one into the active slot. Both now fail against the anchor, which is read-only for
     * everyone else once PMP is locked. On a device this would be a monotonic counter in OTP or flash; here it lives
     * in RAM and lasts until power-off. */
    if (pkg->manifest.svn > anchor->min_svn) {
        anchor->min_svn = pkg->manifest.svn;
        put_s("agent anchor minimum version raised to ");
        put_u(anchor->min_svn);
        put_s("\n");
    }

    /* peak stack: the lowest word that is no longer the paint pattern */
    const uint32_t *p = (const uint32_t *)_agent_stack_bottom;
    while (p < (const uint32_t *)_agent_stack_top && *p == STACK_PAINT)
        p++;
    uint32_t stack_peak = (uint32_t)(_agent_stack_top - (const char *)p);
    uint32_t stack_size = (uint32_t)(_agent_stack_top - _agent_stack_bottom);

    put_s("agent ML-DSA-");
    put_u(OTA_ALG);
    put_s(" package accepted: svn ");
    put_u(pkg->manifest.svn);
    put_s(", image ");
    put_u(pkg->manifest.image_size);
    put_s(" bytes\n");
    put_cycles("agent cycles", &c, total);
#ifdef AGENT_MLDSA_REF
    put_s("agent verify: pq-crystals reference\n");
#else
    put_s("agent verify: low-memory (lib/mldsa-lowmem, unofficial)\n");
#endif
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
