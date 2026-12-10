/* ML-DSA (FIPS 204) verification with a small RAM footprint. See mldsa_verify_lowmem.c. */
#ifndef MLDSA_VERIFY_LOWMEM_H
#define MLDSA_VERIFY_LOWMEM_H
#include <stddef.h>
#include <stdint.h>

/* Same interface and result as the reference crypto_sign_verify (third_party/dilithium/ref/sign.c):
 * 0 if sig is a valid signature of m under context ctx and public key pk, -1 otherwise. */
int mldsa_verify_lowmem(const uint8_t *sig, size_t siglen, const uint8_t *m, size_t mlen,
                        const uint8_t *ctx, size_t ctxlen, const uint8_t *pk);
#endif
