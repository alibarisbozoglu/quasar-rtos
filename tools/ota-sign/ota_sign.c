/* ota_sign: build the trust anchor and the signed update package for an application image (host tool).
 *
 *   ota_sign <image.bin> <image_addr> <svn> <min_svn> <tamper> <package.bin> <anchor.bin>
 *
 * The release key pair is derived from a fixed seed ("QUASAR demo release key"): a DEMO key, not a secret;
 * a product signs in an HSM (REQ-OTA-KEY-01). The anchor gets the hash of that key and min_svn.
 * <tamper> makes a package that the agent must reject, to test it:
 *   none       valid package
 *   image      digest of a modified image (one byte flipped)       -> digest mismatch
 *   signature  one bit of the signature flipped                     -> bad signature
 *   manifest   svn changed after signing                            -> bad signature
 *   key        signed with a different key (its own pk in package)  -> key mismatch
 *   rollback   svn below min_svn, correctly signed (needs min_svn >= 1) -> rollback
 * The tool checks the result with the reference verify: the signature must verify over the package's own
 * manifest and key for none, image, key and rollback, and must not for signature and manifest. Otherwise it
 * fails (exit 1), so a broken package never reaches a build silently.
 * Parameter set: DILITHIUM_MODE at build time (tools/ota-sign/Makefile).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "params.h"
#include "sign.h"
#include "fips202.h"
#include "randombytes.h"
#include "ota_format.h"

static keccak_state rng;
void randombytes(uint8_t *out, size_t outlen) { shake256_squeeze(out, outlen, &rng); }
static void rng_seed(const char *s)
{
    shake256_init(&rng);
    shake256_absorb(&rng, (const uint8_t *)s, strlen(s));
    shake256_finalize(&rng);
}

static void put32(uint32_t *p, uint32_t v) { *p = v; }   /* host is little-endian (checked in main) */

static int write_file(const char *path, const void *p, size_t n)
{
    FILE *f = fopen(path, "wb");
    if (!f || fwrite(p, 1, n, f) != n) { perror(path); return 1; }
    return fclose(f) != 0;
}

int main(int argc, char **argv)
{
    static uint8_t pk[CRYPTO_PUBLICKEYBYTES], sk[CRYPTO_SECRETKEYBYTES];
    static uint8_t pk2[CRYPTO_PUBLICKEYBYTES], sk2[CRYPTO_SECRETKEYBYTES];
    static ota_package_t pkg;
    static ota_anchor_t anchor;
    uint16_t one = 1;
    if (argc != 8) {
        fprintf(stderr, "usage: %s <image.bin> <image_addr> <svn> <min_svn> <tamper> <package.bin> <anchor.bin>\n",
                argv[0]);
        return 2;
    }
    if (*(uint8_t *)&one != 1) { fprintf(stderr, "big-endian host not supported\n"); return 2; }
    const char *tamper = argv[5];
    if (strcmp(tamper, "none") && strcmp(tamper, "image") && strcmp(tamper, "signature") &&
        strcmp(tamper, "manifest") && strcmp(tamper, "key") && strcmp(tamper, "rollback")) {
        fprintf(stderr, "unknown tamper mode %s\n", tamper);
        return 2;
    }

    /* image */
    FILE *f = fopen(argv[1], "rb");
    if (!f) { perror(argv[1]); return 1; }
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *img = malloc(size ? size : 1);
    if (!img || fread(img, 1, size, f) != (size_t)size) { perror(argv[1]); return 1; }
    fclose(f);

    /* keys: the release key, and for tamper=key a second one */
    rng_seed("QUASAR demo release key");
    crypto_sign_keypair(pk, sk);
    rng_seed("QUASAR other key");
    crypto_sign_keypair(pk2, sk2);
    rng_seed("QUASAR signing randomness");

    uint32_t min_svn = (uint32_t)strtoul(argv[4], NULL, 0);
    if (!strcmp(tamper, "rollback") && min_svn == 0) {
        fprintf(stderr, "tamper rollback needs min_svn >= 1 (a version below 0 does not exist)\n");
        return 2;
    }

    /* anchor */
    put32(&anchor.magic, OTA_ANCHOR_MAGIC);
    put32(&anchor.format, OTA_FORMAT);
    put32(&anchor.min_svn, min_svn);
    put32(&anchor.alg, OTA_ALG);
    shake256(anchor.pk_hash, OTA_PK_HASH_BYTES, pk, sizeof pk);

    /* manifest */
    ota_manifest_t *m = &pkg.manifest;
    put32(&m->magic, OTA_MANIFEST_MAGIC);
    put32(&m->format, OTA_FORMAT);
    put32(&m->svn, strcmp(tamper, "rollback") ? (uint32_t)strtoul(argv[3], NULL, 0) : anchor.min_svn - 1);
    put32(&m->alg, OTA_ALG);
    put32(&m->image_addr, (uint32_t)strtoul(argv[2], NULL, 0));
    put32(&m->image_size, (uint32_t)size);
    if (!strcmp(tamper, "image") && size)
        img[size / 2] ^= 0x01;
    shake256(m->digest, OTA_DIGEST_BYTES, img, size);

    /* signature over the manifest */
    int use2 = !strcmp(tamper, "key");
    size_t siglen;
    memcpy(pkg.pk, use2 ? pk2 : pk, sizeof pk);
    crypto_sign_signature(pkg.sig, &siglen, (const uint8_t *)m, sizeof *m, (const uint8_t *)OTA_CONTEXT,
                          sizeof OTA_CONTEXT - 1, use2 ? sk2 : sk);
    if (!strcmp(tamper, "signature"))
        pkg.sig[17] ^= 0x04;
    if (!strcmp(tamper, "manifest"))
        m->svn += 1;

    /* Self-check with the reference verify, over the package's own manifest and key. It must pass for none,
     * image, key and rollback (the signature itself is valid; the agent rejects those for other reasons) and
     * fail for signature and manifest. */
    int ok = crypto_sign_verify(pkg.sig, siglen, (const uint8_t *)m, sizeof *m, (const uint8_t *)OTA_CONTEXT,
                                sizeof OTA_CONTEXT - 1, pkg.pk);
    int must_verify = strcmp(tamper, "signature") && strcmp(tamper, "manifest");
    printf("ota_sign: ML-DSA-%u, image %ld bytes at 0x%lx, svn %u (min %u), tamper %s, package %zu bytes, "
           "reference verify %s\n", OTA_ALG, size, strtoul(argv[2], NULL, 0), m->svn, anchor.min_svn, tamper,
           sizeof pkg, ok == 0 ? "ok" : "fails");
    if ((ok == 0) != must_verify) {
        fprintf(stderr, "ota_sign: self-check failed: the reference verify should %s for tamper %s\n",
                must_verify ? "pass" : "fail", tamper);
        return 1;
    }
    return write_file(argv[6], &pkg, sizeof pkg) || write_file(argv[7], &anchor, sizeof anchor);
}
