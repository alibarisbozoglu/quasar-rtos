/* QUASAR OTA demo format: trust anchor and update package (shared by tools/ota-sign and the boot agent).
 *
 * Trust anchor (immutable, PMP read-only after boot): hash of the release public key and the lowest
 * accepted security version (REQ-OTA-KEY-02; the minimum version stands in for a persistent counter).
 *
 * Update package: a manifest signed with ML-DSA (FIPS 204) under a dedicated context string
 * (REQ-OTA-AUTH-01/02), the public key it verifies against, and the signature. The manifest binds the image
 * load address, size and its SHAKE256-512 digest (REQ-OTA-AUTH-03: >= 384-bit digest, SHAKE preferred) and
 * a security version (rollback protection).
 *
 * All integers little-endian. The ML-DSA parameter set comes from DILITHIUM_MODE (params.h).
 */
#ifndef OTA_FORMAT_H
#define OTA_FORMAT_H
#include <stdint.h>
#include "params.h"

#define OTA_ANCHOR_MAGIC   0x434e4151u            /* "QANC" */
#define OTA_MANIFEST_MAGIC 0x41544f51u            /* "QOTA" */
#define OTA_FORMAT         1u
#define OTA_CONTEXT        "QUASAR-OTA-manifest-v1"  /* ML-DSA context string, without the terminating 0 */
#define OTA_PK_HASH_BYTES  32
#define OTA_DIGEST_BYTES   64
#define OTA_ALG            (DILITHIUM_MODE == 2 ? 44u : DILITHIUM_MODE == 3 ? 65u : 87u)  /* ML-DSA-<alg> */

typedef struct {
    uint32_t magic;                               /* OTA_ANCHOR_MAGIC */
    uint32_t format;                              /* OTA_FORMAT */
    uint32_t min_svn;                             /* lowest security version accepted */
    uint32_t alg;                                 /* OTA_ALG */
    uint8_t  pk_hash[OTA_PK_HASH_BYTES];          /* SHAKE256-256 of the public key */
} ota_anchor_t;

typedef struct {
    uint32_t magic;                               /* OTA_MANIFEST_MAGIC */
    uint32_t format;                              /* OTA_FORMAT */
    uint32_t svn;                                 /* security version of the image */
    uint32_t alg;                                 /* OTA_ALG */
    uint32_t image_addr;                          /* load address of the image */
    uint32_t image_size;                          /* bytes */
    uint8_t  digest[OTA_DIGEST_BYTES];            /* SHAKE256-512 of the image */
} ota_manifest_t;

typedef struct {
    ota_manifest_t manifest;                      /* the signed message */
    uint8_t pk[CRYPTO_PUBLICKEYBYTES];
    uint8_t sig[CRYPTO_BYTES];
} ota_package_t;

/* reasons the agent rejects a package: printed as "agent REJECT <text> (reason N)" in the log (the
 * simulator itself exits with status 0 either way) */
enum ota_reject {
    OTA_OK = 0,
    OTA_BAD_ANCHOR = 1,                           /* anchor magic / format / algorithm */
    OTA_BAD_MANIFEST = 2,                         /* manifest magic / format / algorithm / address / size */
    OTA_KEY_MISMATCH = 3,                         /* public key hash differs from the anchor */
    OTA_ROLLBACK = 4,                             /* svn below the anchor's minimum */
    OTA_DIGEST_MISMATCH = 5,                      /* image digest differs from the manifest */
    OTA_BAD_SIGNATURE = 6,                        /* ML-DSA verification failed */
};
#endif
