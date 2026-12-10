/* QUASAR OTA demo format: trust anchor and update package (shared by tools/ota-sign and the boot agent).
 *
 * Trust anchor (immutable, PMP read-only after boot): hash of the release public key and the lowest
 * accepted security version (REQ-OTA-KEY-02). The minimum version stands in for a monotonic counter: the boot
 * agent raises it when it installs an update (in RAM here, so until power-off; OTP or flash on a device).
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

/* Staging region (platforms that receive updates): the application writes a received update here and marks
 * it pending, then resets; the boot agent checks it and installs it or rejects it, and records the outcome.
 * Layout: this header, then the image (image_size bytes). Not protected: everything in it is checked. */
#define OTA_STAGING_MAGIC   0x47545351u           /* "QSTG" */
#define OTA_STAGE_PENDING   0x444e4550u           /* "PEND"  multi-bit state values */
#define OTA_STAGE_INSTALLED 0x4c54534eu           /* "NSTL" */
#define OTA_STAGE_REJECTED  0x4a434552u           /* "REJC" */
typedef struct {
    uint32_t magic;                               /* OTA_STAGING_MAGIC */
    uint32_t state;                               /* OTA_STAGE_*, anything else = empty */
    uint32_t reason;                              /* enum ota_reject when rejected */
    uint32_t image_size;
    ota_package_t package;
    /* image bytes follow (4-byte aligned: sizeof(ota_package_t) is rounded up by the compiler) */
} ota_staging_t;

/* Update stream over the UART (application <- host, tools/ota-send): this header, then the package
 * (package_size bytes = sizeof(ota_package_t)), then the image. crc32 (IEEE 802.3) covers package and image;
 * it only catches transfer errors, the agent does the real checks. */
#define OTA_STREAM_MAGIC    0x44505551u           /* "QUPD" */
typedef struct {
    uint32_t magic, package_size, image_size, crc32;
} ota_stream_hdr_t;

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
