/* ML-DSA (FIPS 204) verification with a small RAM footprint.
 *
 * The pq-crystals reference crypto_sign_verify_internal (third_party/dilithium/ref/sign.c) holds the whole
 * matrix A (K x L polynomials) and the vectors z, t1, w1 and h at once: about 55 KB for ML-DSA-65. This file
 * does exactly the same arithmetic, in the same order for each coefficient, but one row of A at a time:
 *
 *   for each row i:   w = sum_j A[i][j] * z^[j]          A[i][j] expanded when needed (poly_uniform)
 *                     w = w - c^ * NTT(t1[i] << d)       t1[i] unpacked from pk when needed
 *                     w = caddq(invNTT(reduce(w)))
 *                     w1[i] = UseHint(h[i], w)            h[i] decoded from sig when needed
 *                     SHAKE256 absorb pack(w1[i])        the challenge hash is computed incrementally
 *
 * Live at once: z^ (L polynomials, NTT domain), c^, two temporaries, one SHAKE256 state, plus the
 * reference functions' own buffers: about 9.5 KB for ML-DSA-65. Only the reference library's own functions
 * are used for the arithmetic (unchanged); the result is bit-identical (lib/mldsa-lowmem/test checks it).
 *
 * The parameter set comes from DILITHIUM_MODE (2, 3, 5 = ML-DSA-44, -65, -87), as for the reference code.
 */
#include <stdint.h>
#include <stddef.h>
#include "params.h"
#include "poly.h"
#include "fips202.h"
#include "mldsa_verify_lowmem.h"

/* Validate the hint encoding exactly as the reference unpack_sig does, without expanding it.
 * hints = the OMEGA + K bytes after c~ and z in the signature. Returns 0 if well formed. */
static int hints_check(const uint8_t *hints)
{
    unsigned int i, j, k = 0;
    for (i = 0; i < K; ++i) {
        if (hints[OMEGA + i] < k || hints[OMEGA + i] > OMEGA)
            return 1;
        for (j = k; j < hints[OMEGA + i]; ++j)
            if (j > k && hints[j] <= hints[j - 1])     /* strictly increasing within a row */
                return 1;
        k = hints[OMEGA + i];
    }
    for (j = k; j < OMEGA; ++j)                        /* unused index bytes are zero */
        if (hints[j])
            return 1;
    return 0;
}

/* h[i] as a polynomial (0/1 coefficients); the encoding has been checked by hints_check */
static void hint_row(poly *h, const uint8_t *hints, unsigned int i)
{
    unsigned int j, start = i ? hints[OMEGA + i - 1] : 0;
    for (j = 0; j < N; ++j)
        h->coeffs[j] = 0;
    for (j = start; j < hints[OMEGA + i]; ++j)
        h->coeffs[hints[j]] = 1;
}

int mldsa_verify_lowmem(const uint8_t *sig, size_t siglen, const uint8_t *m, size_t mlen,
                        const uint8_t *ctx, size_t ctxlen, const uint8_t *pk)
{
    unsigned int i, j;
    uint8_t mu[CRHBYTES];
    uint8_t c2[CTILDEBYTES];
    uint8_t w1packed[POLYW1_PACKEDBYTES];
    uint8_t pre[2];
    poly zhat[L], chat, w, t;
    keccak_state state;
    const uint8_t *rho = pk;
    const uint8_t *t1packed = pk + SEEDBYTES;
    const uint8_t *ctilde = sig;
    const uint8_t *zpacked = sig + CTILDEBYTES;
    const uint8_t *hints = sig + CTILDEBYTES + L * POLYZ_PACKEDBYTES;

    if (siglen != CRYPTO_BYTES || ctxlen > 255)
        return -1;

    /* z: unpack, check the norm (all of z first, as the reference), then NTT */
    for (j = 0; j < L; ++j)
        polyz_unpack(&zhat[j], zpacked + j * POLYZ_PACKEDBYTES);
    if (hints_check(hints))
        return -1;
    for (j = 0; j < L; ++j)
        if (poly_chknorm(&zhat[j], GAMMA1 - BETA))
            return -1;

    /* mu = H(H(pk), 0, ctxlen, ctx, m), as crypto_sign_verify with pre = (0, ctxlen, ctx) */
    shake256(mu, TRBYTES, pk, CRYPTO_PUBLICKEYBYTES);
    pre[0] = 0;
    pre[1] = (uint8_t)ctxlen;
    shake256_init(&state);
    shake256_absorb(&state, mu, TRBYTES);
    shake256_absorb(&state, pre, 2);
    shake256_absorb(&state, ctx, ctxlen);
    shake256_absorb(&state, m, mlen);
    shake256_finalize(&state);
    shake256_squeeze(mu, CRHBYTES, &state);

    poly_challenge(&chat, ctilde);
    for (j = 0; j < L; ++j)
        poly_ntt(&zhat[j]);
    poly_ntt(&chat);

    /* challenge hash, absorbed row by row */
    shake256_init(&state);
    shake256_absorb(&state, mu, CRHBYTES);

    for (i = 0; i < K; ++i) {
        /* w = A[i] . z^  (polyvecl_pointwise_acc_montgomery) */
        poly_uniform(&t, rho, (uint16_t)((i << 8) + 0));
        poly_pointwise_montgomery(&w, &t, &zhat[0]);
        for (j = 1; j < L; ++j) {
            poly_uniform(&t, rho, (uint16_t)((i << 8) + j));
            poly_pointwise_montgomery(&t, &t, &zhat[j]);
            poly_add(&w, &w, &t);
        }
        /* t = c^ * NTT(t1[i] << d)  (polyveck_shiftl, polyveck_ntt, polyveck_pointwise_poly_montgomery) */
        polyt1_unpack(&t, t1packed + i * POLYT1_PACKEDBYTES);
        poly_shiftl(&t);
        poly_ntt(&t);
        poly_pointwise_montgomery(&t, &chat, &t);
        /* w1[i] = UseHint(h[i], caddq(invNTT(reduce(w - t)))) */
        poly_sub(&w, &w, &t);
        poly_reduce(&w);
        poly_invntt_tomont(&w);
        poly_caddq(&w);
        hint_row(&t, hints, i);
        poly_use_hint(&w, &w, &t);
        polyw1_pack(w1packed, &w);
        shake256_absorb(&state, w1packed, POLYW1_PACKEDBYTES);
    }

    shake256_finalize(&state);
    shake256_squeeze(c2, CTILDEBYTES, &state);
    for (i = 0; i < CTILDEBYTES; ++i)
        if (ctilde[i] != c2[i])
            return -1;
    return 0;
}
