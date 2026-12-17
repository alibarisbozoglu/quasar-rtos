#include <stddef.h>
#include "verify.h"
#include "params.h"
#include "sign.h"
#include "ota_format.h"
#ifdef VERIFY_LOWMEM
#include "mldsa_verify_lowmem.h"
#define VERIFY mldsa_verify_lowmem
const char verify_name[] = "low-memory";
#else
#define VERIFY crypto_sign_verify
const char verify_name[] = "reference";
#endif

static const uint8_t package[] __attribute__((aligned(4))) = {
#include "package.inc"
};
_Static_assert(sizeof(package) == sizeof(ota_package_t), "package size");
_Static_assert(CRYPTO_BYTES <= VERIFY_SIG_MAX, "signature size");
#define PKG ((const ota_package_t *)package)

const unsigned int verify_alg = OTA_ALG, verify_sig_bytes = CRYPTO_BYTES, verify_package_bytes = sizeof(package);

const uint8_t *verify_package_sig(void) { return PKG->sig; }

int verify_run(const uint8_t *sig)
{
	return VERIFY(sig, CRYPTO_BYTES, (const uint8_t *)&PKG->manifest, sizeof(PKG->manifest),
		      (const uint8_t *)OTA_CONTEXT, sizeof(OTA_CONTEXT) - 1, PKG->pk);
}

/* sign.c refers to it for key generation and signing; never called here */
void randombytes(uint8_t *out, size_t outlen)
{
	(void)out;
	(void)outlen;
	for (;;) {
	}
}
