/* Host check: mldsa_verify_lowmem must give the same result as the reference crypto_sign_verify on valid
 * signatures and on every kind of corrupted input. Deterministic (randombytes below is seeded).
 *   valid      random message (0..300 bytes) and context (0..255 bytes): both must return 0
 *   sigflip    one random bit of the signature flipped
 *   pkflip     one random bit of the public key flipped
 *   msgflip    one random bit of the message flipped (messages of at least 1 byte)
 *   ctxchange  context with one byte changed or one byte longer
 *   siglen     signature length off by one
 *   hint       malformed hints: row count above OMEGA, decreasing counts, unsorted or repeated indices,
 *              non-zero unused index bytes
 *   znorm      one z coefficient set to +-(GAMMA1-BETA) (must be rejected) or +-(GAMMA1-BETA-1) (passes the
 *              norm check, then must fail the challenge check)
 * Every case: result(lowmem) == result(ref); counts of accepted/rejected are printed. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "params.h"
#include "sign.h"
#include "poly.h"
#include "packing.h"
#include "fips202.h"
#include "randombytes.h"
#include "mldsa_verify_lowmem.h"

static keccak_state rng;
void randombytes(uint8_t *out, size_t outlen) { shake256_squeeze(out, outlen, &rng); }
static uint32_t rnd(uint32_t n) { uint8_t b[4]; randombytes(b, 4); return (b[0] | b[1] << 8 | b[2] << 16 | (uint32_t)b[3] << 24) % n; }

static unsigned cases, mismatches, accepted;

static void compare(const char *name, const uint8_t *sig, size_t siglen, const uint8_t *m, size_t mlen,
                    const uint8_t *ctx, size_t ctxlen, const uint8_t *pk, int must_accept)
{
    int r = crypto_sign_verify(sig, siglen, m, mlen, ctx, ctxlen, pk);
    int l = mldsa_verify_lowmem(sig, siglen, m, mlen, ctx, ctxlen, pk);
    cases++;
    accepted += (l == 0);
    if (r != l || (must_accept && l != 0)) {
        if (mismatches++ < 10)
            printf("MISMATCH %s: ref %d lowmem %d\n", name, r, l);
    }
}

int main(int argc, char **argv)
{
    unsigned iters = argc > 1 ? (unsigned)atoi(argv[1]) : 100;
    static uint8_t pk[CRYPTO_PUBLICKEYBYTES], sk[CRYPTO_SECRETKEYBYTES], sig[CRYPTO_BYTES + 1], bad[CRYPTO_BYTES + 1];
    static uint8_t badpk[CRYPTO_PUBLICKEYBYTES], m[301], ctx[256];
    uint8_t seed[8] = { 'q', 'u', 'a', 's', 'a', 'r', DILITHIUM_MODE, 0 };
    size_t siglen;
    shake256_init(&rng);
    shake256_absorb(&rng, seed, sizeof seed);
    shake256_finalize(&rng);

    for (unsigned it = 0; it < iters; it++) {
        size_t mlen = rnd(301), ctxlen = rnd(256);
        randombytes(m, mlen);
        randombytes(ctx, ctxlen);
        crypto_sign_keypair(pk, sk);
        crypto_sign_signature(sig, &siglen, m, mlen, ctx, ctxlen, sk);
        unsigned acc0 = accepted;
        compare("valid", sig, siglen, m, mlen, ctx, ctxlen, pk, 1);

        for (int k = 0; k < 8; k++) {
            memcpy(bad, sig, CRYPTO_BYTES);
            uint32_t bit = rnd(8 * CRYPTO_BYTES);
            bad[bit / 8] ^= 1 << (bit % 8);
            compare("sigflip", bad, CRYPTO_BYTES, m, mlen, ctx, ctxlen, pk, 0);
        }
        for (int k = 0; k < 4; k++) {
            memcpy(badpk, pk, sizeof pk);
            uint32_t bit = rnd(8 * CRYPTO_PUBLICKEYBYTES);
            badpk[bit / 8] ^= 1 << (bit % 8);
            compare("pkflip", sig, CRYPTO_BYTES, m, mlen, ctx, ctxlen, badpk, 0);
        }
        if (mlen) {
            uint32_t bit = rnd(8 * mlen);
            m[bit / 8] ^= 1 << (bit % 8);
            compare("msgflip", sig, CRYPTO_BYTES, m, mlen, ctx, ctxlen, pk, 0);
            m[bit / 8] ^= 1 << (bit % 8);
        }
        if (ctxlen) {
            uint32_t b = rnd(ctxlen);
            ctx[b] ^= 0x01;
            compare("ctxchange", sig, CRYPTO_BYTES, m, mlen, ctx, ctxlen, pk, 0);
            ctx[b] ^= 0x01;
        }
        if (ctxlen < 255)
            compare("ctxlonger", sig, CRYPTO_BYTES, m, mlen, ctx, ctxlen + 1, pk, 0);
        compare("siglen-1", sig, CRYPTO_BYTES - 1, m, mlen, ctx, ctxlen, pk, 0);
        memcpy(bad, sig, CRYPTO_BYTES); bad[CRYPTO_BYTES] = 0;
        compare("siglen+1", bad, CRYPTO_BYTES + 1, m, mlen, ctx, ctxlen, pk, 0);

        /* malformed hints */
        uint8_t *h = bad + CTILDEBYTES + L * POLYZ_PACKEDBYTES;
        const uint8_t *h0 = sig + CTILDEBYTES + L * POLYZ_PACKEDBYTES;
        memcpy(bad, sig, CRYPTO_BYTES); h[OMEGA + K - 1] = OMEGA + 1;
        compare("hint>omega", bad, CRYPTO_BYTES, m, mlen, ctx, ctxlen, pk, 0);
        if (h0[OMEGA] > 0) {                              /* row 1 ends before row 0 (decreasing counts) */
            memcpy(bad, sig, CRYPTO_BYTES); h[OMEGA + 1] = h0[OMEGA] - 1;
            compare("hintcount", bad, CRYPTO_BYTES, m, mlen, ctx, ctxlen, pk, 0);
        }
        for (unsigned i = 0; i < K; i++) {                /* swap / repeat two indices of a row */
            unsigned s = i ? h0[OMEGA + i - 1] : 0, e = h0[OMEGA + i];
            if (e - s >= 2) {
                memcpy(bad, sig, CRYPTO_BYTES);
                uint8_t tmp = h[s]; h[s] = h[s + 1]; h[s + 1] = tmp;
                compare("hintorder", bad, CRYPTO_BYTES, m, mlen, ctx, ctxlen, pk, 0);
                memcpy(bad, sig, CRYPTO_BYTES); h[s + 1] = h[s];
                compare("hintrepeat", bad, CRYPTO_BYTES, m, mlen, ctx, ctxlen, pk, 0);
                break;
            }
        }
        if (h0[OMEGA + K - 1] < OMEGA) {
            memcpy(bad, sig, CRYPTO_BYTES); h[OMEGA - 1] = 1;
            compare("hintextra", bad, CRYPTO_BYTES, m, mlen, ctx, ctxlen, pk, 0);
        }

        /* z at and just inside the norm bound */
        static const int32_t edge[4] = { GAMMA1 - BETA, -(GAMMA1 - BETA), GAMMA1 - BETA - 1, -(GAMMA1 - BETA - 1) };
        for (int k = 0; k < 4; k++) {
            poly z;
            unsigned jz = rnd(L), cz = rnd(N);
            memcpy(bad, sig, CRYPTO_BYTES);
            polyz_unpack(&z, bad + CTILDEBYTES + jz * POLYZ_PACKEDBYTES);
            z.coeffs[cz] = edge[k];
            polyz_pack(bad + CTILDEBYTES + jz * POLYZ_PACKEDBYTES, &z);
            compare("znorm", bad, CRYPTO_BYTES, m, mlen, ctx, ctxlen, pk, 0);
        }
        if (accepted != acc0 + 1 && mismatches < 10)
            printf("note: iteration %u accepted %u inputs (expected only the valid one)\n", it, accepted - acc0);
    }
    printf("ML-DSA-%s: %u cases, %u accepted, %u mismatches -> %s\n",
           DILITHIUM_MODE == 2 ? "44" : DILITHIUM_MODE == 3 ? "65" : "87", cases, accepted, mismatches,
           mismatches ? "FAIL" : "PASS");
    return mismatches != 0;
}
