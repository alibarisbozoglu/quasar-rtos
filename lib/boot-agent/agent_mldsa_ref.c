/* The pq-crystals reference ML-DSA verify (third_party/dilithium/ref, unchanged), compiled into the update
 * agent: MLDSA_VERIFY=ref, the default (mk/boot-agent.mk). Its verify keeps the whole matrix A and the vectors on the stack,
 * about 37 KB for ML-DSA-44, 58 KB for ML-DSA-65 and more than 64 KB for ML-DSA-87, so the agent data region has 128 KiB
 * (one size for all three).
 *
 * The object is named lib_boot-agent_agent_mldsa_ref.c.o, so link.ld puts it into the agent regions. */
#include "sign.c"
#include "packing.c"
#include "polyvec.c"

/* sign.c's key generation and signing call randombytes; the agent only verifies, and --gc-sections drops
 * them, but the self-containment check (ld -r + nm -u) sees the reference. Never called. */
void randombytes(uint8_t *out, size_t outlen)
{
    (void)out;
    (void)outlen;
    for (;;) {
    }
}
