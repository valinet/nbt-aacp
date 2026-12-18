/* nbt_carplay: RFC 8439 Poly1305 with 2-lane SSE2 (r^2, 26-bit limbs) for 32-bit x86 Atom + portable scalar fallback.
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Self-contained header (shares runtime dispatch, CP_SSE2_FN, and cp_wipe with cp_simd.h) so host tests can verify
 * and benchmark it without Mbed TLS.
 * Targets QNX 6.5 / GCC 4.4.2 (-O2 -Wall -Wextra -Wc,-std=gnu99, no global -msse2, 4-byte stack alignment)
 * as well as modern GCC/Clang on i386, x86_64, and non-x86 hosts.
 *
 * 2-lane SSE2 design (fits in i386's 8 XMM registers with zero spills):
 *   - 26-bit radix: 5 limbs h0..h4, each held as two 64-bit lanes [lane0, lane1].
 *   - Main loop processes 2 x 16-byte blocks (32 bytes) per iteration:
 *       H = (H + [M_{2k}, M_{2k+1}]) * [r^2, r^2]  (mod 2^130 - 5)
 *     and the final pair multiplies by [r^2, r], then lane0 + lane1 merges into scalar h0..h4.
 *   - For 32-byte-aligned AAD (e.g. CarPlay screen's 128-byte header), AAD and ciphertext stream continuously through
 *     one 2-lane workspace with a single r^2 setup, one lane merge, and one wipe.
 *   - Small messages (< CP_POLY_SSE2_MIN_BLOCKS total full blocks) stay in a tiny 56-byte scalar stack frame,
 *     skipping r^2 setup and SIMD workspace allocation/wipe completely.
 *   - Parallel 7-step carry chain proves fixed-point bound h_i < 2^26 + 52 (accumulators < 2^58 << 2^64).
 *   - Constant-time final reduction mod (2^130 - 5).
 */
#ifndef NBT_CARPLAY_CP_POLY1305_SSE2_H
#define NBT_CARPLAY_CP_POLY1305_SSE2_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "cp_simd.h"

#define CP_POLY_FN static __attribute__((unused))

#if !defined(CP_POLY_SSE2_MIN_BLOCKS)
#define CP_POLY_SSE2_MIN_BLOCKS 8u   /* >= 128 B total full blocks: beats scalar on both x86_64 (1.17x) and i686 (1.38x) */
#endif

CP_POLY_FN uint32_t cp_poly_load32le(const unsigned char* p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

CP_POLY_FN void cp_poly_store32le(unsigned char* p, uint32_t v)
{
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
    p[2] = (unsigned char)(v >> 16);
    p[3] = (unsigned char)(v >> 24);
}

CP_POLY_FN void cp_poly_store64le(unsigned char* p, uint64_t v)
{
    cp_poly_store32le(p, (uint32_t)v);
    cp_poly_store32le(p + 4, (uint32_t)(v >> 32));
}

/* Clamp and unpack 16-byte key r into 26-bit limbs r[0..4] and s[0..3] = 5 * r[1..4]. */
CP_POLY_FN void cp_poly_clamp_r(const unsigned char key[16], uint32_t r[5], uint32_t s[4])
{
    const uint32_t t0 = cp_poly_load32le(key + 0) & 0x0fffffffu;
    const uint32_t t1 = cp_poly_load32le(key + 4) & 0x0ffffffcu;
    const uint32_t t2 = cp_poly_load32le(key + 8) & 0x0ffffffcu;
    const uint32_t t3 = cp_poly_load32le(key + 12) & 0x0ffffffcu;
    r[0] = t0 & 0x03ffffffu;
    r[1] = ((t0 >> 26) | (t1 << 6)) & 0x03ffffffu;
    r[2] = ((t1 >> 20) | (t2 << 12)) & 0x03ffffffu;
    r[3] = ((t2 >> 14) | (t3 << 18)) & 0x03ffffffu;
    r[4] = t3 >> 8;
    s[0] = r[1] * 5u;
    s[1] = r[2] * 5u;
    s[2] = r[3] * 5u;
    s[3] = r[4] * 5u;
}

/* Scalar 26-bit multiplication: out = a * b (mod 2^130 - 5), where bs[i] = 5 * b[i+1].
 * Assumes each limb of a < 2^27 + 512 and b < 2^26. Output limbs satisfy out[0,2,3,4] < 2^26, out[1] < 2^26 + 52. */
CP_POLY_FN void cp_poly_mul_scalar(uint32_t out[5], const uint32_t a[5], const uint32_t b[5], const uint32_t bs[4])
{
    const uint32_t a0 = a[0], a1 = a[1], a2 = a[2], a3 = a[3], a4 = a[4];
    const uint32_t b0 = b[0], b1 = b[1], b2 = b[2], b3 = b[3], b4 = b[4];
    const uint32_t s1 = bs[0], s2 = bs[1], s3 = bs[2], s4 = bs[3];
    uint64_t d0 = (uint64_t)a0 * b0 + (uint64_t)a1 * s4 + (uint64_t)a2 * s3 + (uint64_t)a3 * s2 + (uint64_t)a4 * s1;
    uint64_t d1 = (uint64_t)a0 * b1 + (uint64_t)a1 * b0 + (uint64_t)a2 * s4 + (uint64_t)a3 * s3 + (uint64_t)a4 * s2;
    uint64_t d2 = (uint64_t)a0 * b2 + (uint64_t)a1 * b1 + (uint64_t)a2 * b0 + (uint64_t)a3 * s4 + (uint64_t)a4 * s3;
    uint64_t d3 = (uint64_t)a0 * b3 + (uint64_t)a1 * b2 + (uint64_t)a2 * b1 + (uint64_t)a3 * b0 + (uint64_t)a4 * s4;
    uint64_t d4 = (uint64_t)a0 * b4 + (uint64_t)a1 * b3 + (uint64_t)a2 * b2 + (uint64_t)a3 * b1 + (uint64_t)a4 * b0;
    uint32_t c;
    c = (uint32_t)(d0 >> 26); out[0] = (uint32_t)d0 & 0x03ffffffu; d1 += c;
    c = (uint32_t)(d1 >> 26); out[1] = (uint32_t)d1 & 0x03ffffffu; d2 += c;
    c = (uint32_t)(d2 >> 26); out[2] = (uint32_t)d2 & 0x03ffffffu; d3 += c;
    c = (uint32_t)(d3 >> 26); out[3] = (uint32_t)d3 & 0x03ffffffu; d4 += c;
    c = (uint32_t)(d4 >> 26); out[4] = (uint32_t)d4 & 0x03ffffffu; out[0] += c * 5u;
    c = out[0] >> 26;         out[0] &= 0x03ffffffu;               out[1] += c;
}

/* Absorb one 16-byte block into scalar accumulator h[0..4]; hibit = (1u << 24) for full blocks, 0 for raw padded tail. */
CP_POLY_FN void cp_poly_block_scalar(uint32_t h[5], const uint32_t r[5], const uint32_t s[4],
                                     const unsigned char m[16], uint32_t hibit)
{
    const uint32_t w0 = cp_poly_load32le(m + 0);
    const uint32_t w1 = cp_poly_load32le(m + 4);
    const uint32_t w2 = cp_poly_load32le(m + 8);
    const uint32_t w3 = cp_poly_load32le(m + 12);
    h[0] += w0 & 0x03ffffffu;
    h[1] += ((w0 >> 26) | (w1 << 6)) & 0x03ffffffu;
    h[2] += ((w1 >> 20) | (w2 << 12)) & 0x03ffffffu;
    h[3] += ((w2 >> 14) | (w3 << 18)) & 0x03ffffffu;
    h[4] += (w3 >> 8) | hibit;
    cp_poly_mul_scalar(h, h, r, s);
}

/* Absorb an arbitrary buffer + RFC 8439 AEAD zero-padding to 16 bytes using scalar 26-bit blocks. */
CP_POLY_FN void cp_poly_aead_chunk_scalar(uint32_t h[5], const uint32_t r[5], const uint32_t s[4],
                                          const unsigned char* m, size_t n)
{
    while (n >= 16u) {
        cp_poly_block_scalar(h, r, s, m, 0x01000000u);
        m += 16;
        n -= 16;
    }
    if (n) {
        unsigned char pad[16];
        memset(pad, 0, sizeof(pad));
        memcpy(pad, m, n);
        cp_poly_block_scalar(h, r, s, pad, 0x01000000u);
    }
}

/* Constant-time full reduction mod (2^130 - 5) and addition of s = key[16..31] mod 2^128. */
CP_POLY_FN void cp_poly_finish(uint32_t h[5], const unsigned char key16[16], unsigned char tag[16])
{
    uint32_t h0 = h[0], h1 = h[1], h2 = h[2], h3 = h[3], h4 = h[4];
    uint32_t c, g0, g1, g2, g3, g4, mask;
    uint64_t f;

    /* Full carry propagation ensures h0..h3 < 2^26 and h4 <= 2^26 (and if h4 == 2^26, H >= p so g is selected). */
    c = h0 >> 26; h0 &= 0x03ffffffu; h1 += c;
    c = h1 >> 26; h1 &= 0x03ffffffu; h2 += c;
    c = h2 >> 26; h2 &= 0x03ffffffu; h3 += c;
    c = h3 >> 26; h3 &= 0x03ffffffu; h4 += c;
    c = h4 >> 26; h4 &= 0x03ffffffu; h0 += c * 5u;
    c = h0 >> 26; h0 &= 0x03ffffffu; h1 += c;
    c = h1 >> 26; h1 &= 0x03ffffffu; h2 += c;
    c = h2 >> 26; h2 &= 0x03ffffffu; h3 += c;
    c = h3 >> 26; h3 &= 0x03ffffffu; h4 += c;

    /* Compute g = h + 5 - 2^130; select g iff h >= 2^130 - 5 (i.e. sign bit of g4 is 0). */
    g0 = h0 + 5u; c = g0 >> 26; g0 &= 0x03ffffffu;
    g1 = h1 + c;  c = g1 >> 26; g1 &= 0x03ffffffu;
    g2 = h2 + c;  c = g2 >> 26; g2 &= 0x03ffffffu;
    g3 = h3 + c;  c = g3 >> 26; g3 &= 0x03ffffffu;
    g4 = h4 + c - (1u << 26);

    mask = (g4 >> 31) - 1u; /* 0xffffffff if h >= p, 0 if h < p */
    g0 &= mask; g1 &= mask; g2 &= mask; g3 &= mask; g4 &= mask;
    mask = ~mask;
    h0 = (h0 & mask) | g0;
    h1 = (h1 & mask) | g1;
    h2 = (h2 & mask) | g2;
    h3 = (h3 & mask) | g3;
    h4 = (h4 & mask) | g4;

    /* Pack 128 low bits and add key[16..31] mod 2^128. */
    f  = (uint64_t)(h0 | (h1 << 26))         + cp_poly_load32le(key16 + 0);  cp_poly_store32le(tag + 0,  (uint32_t)f); f >>= 32;
    f += (uint64_t)((h1 >> 6)  | (h2 << 20)) + cp_poly_load32le(key16 + 4);  cp_poly_store32le(tag + 4,  (uint32_t)f); f >>= 32;
    f += (uint64_t)((h2 >> 12) | (h3 << 14)) + cp_poly_load32le(key16 + 8);  cp_poly_store32le(tag + 8,  (uint32_t)f); f >>= 32;
    f += (uint64_t)((h3 >> 18) | (h4 << 8))  + cp_poly_load32le(key16 + 12); cp_poly_store32le(tag + 12, (uint32_t)f);
}

#if defined(CP_SIMD)

/* 16-byte aligned state layout for the SSE2 inline-asm kernel.
 * Every offset from st is 0..96 (disp8), and from (rt + 16) is -16..112 (disp8). */
struct cp_poly_sse2_state {
    uint64_t h[5][2];      /*  0.. 79: [lane0, lane1] limbs h0..h4 */
    uint64_t mask26[2];    /* 80.. 95: {0x03ffffff, 0x03ffffff} */
    uint64_t hibit[2];     /* 96..111: {0x01000000, 0x01000000} */
};

struct cp_poly_sse2_r {
    uint64_t r[5][2];      /*  0.. 79: r0..r4 (base+16 -> -16.. 48) */
    uint64_t s[4][2];      /* 80..143: s1..s4 (base+16 ->  64..112) */
};

/* Process `npairs` pairs of 16-byte blocks (32 * npairs bytes) in 2-lane SSE2.
 * Each iteration: h = (h + [M_{2k}, M_{2k+1}]) * rt (mod 2^130 - 5), using 0 XMM spills on i386.
 * Scheduled for in-order Intel Atom (Bonnell): 3-register rotating product pipeline (xmm5/6/7) hides
 * 5-cycle pmuludq latency continuously across rows j=1..4, and interleaved unpack/carry fills dual issue.
 * `st` and `rt` must be 16-byte aligned. `in` may have any alignment. `npairs` must be >= 1. */
CP_SSE2_FN void cp_poly_pairs_sse2(struct cp_poly_sse2_state* st, const struct cp_poly_sse2_r* rt,
                                   const unsigned char* in, size_t npairs)
{
    const unsigned char* rbase = (const unsigned char*)rt + 16;
    __asm__ __volatile__(
        "movdqa  80(%2), %%xmm7\n\t"    /* xmm7 = mask26 */
        "1:\n\t"
        /* Load 2 x 16-byte blocks and transpose into lo64 (xmm2) and hi64 (xmm0) */
        "movdqu   0(%0), %%xmm0\n\t"
        "movdqu  16(%0), %%xmm1\n\t"
        "movdqa  %%xmm0, %%xmm2\n\t"
        "punpcklqdq %%xmm1, %%xmm2\n\t" /* xmm2 = [M0[0..7],  M1[0..7]] */
        "punpckhqdq %%xmm1, %%xmm0\n\t" /* xmm0 = [M0[8..15], M1[8..15]] */

        /* Interleaved unpack of 5 x 26-bit limbs + add into st->h[0..4] (h0 kept in xmm1, not stored) */
        "movdqa  %%xmm2, %%xmm1\n\t"    /* m0 */
        "movdqa  %%xmm2, %%xmm3\n\t"    /* m1 */
        "movdqa  %%xmm0, %%xmm4\n\t"    /* m2 hi */
        "movdqa  %%xmm0, %%xmm5\n\t"    /* m3 */
        "psrlq   $26, %%xmm3\n\t"
        "psrlq   $52, %%xmm2\n\t"
        "psllq   $12, %%xmm4\n\t"
        "psrlq   $14, %%xmm5\n\t"
        "psrlq   $40, %%xmm0\n\t"
        "pand    %%xmm7, %%xmm1\n\t"
        "pand    %%xmm7, %%xmm3\n\t"
        "por     %%xmm4, %%xmm2\n\t"
        "pand    %%xmm7, %%xmm5\n\t"
        "por     96(%2), %%xmm0\n\t"    /* | hibit */
        "paddq    0(%2), %%xmm1\n\t"    /* xmm1 = h0 + m0 (consumed directly by j=0) */
        "paddq   16(%2), %%xmm3\n\t"    /* xmm3 = h1 + m1 */
        "pand    %%xmm7, %%xmm2\n\t"
        "paddq   48(%2), %%xmm5\n\t"    /* xmm5 = h3 + m3 */
        "paddq   64(%2), %%xmm0\n\t"    /* xmm0 = h4 + m4 */
        "paddq   32(%2), %%xmm2\n\t"    /* xmm2 = h2 + m2 */
        "movdqa  %%xmm3, 16(%2)\n\t"
        "movdqa  %%xmm5, 48(%2)\n\t"
        "movdqa  %%xmm0, 64(%2)\n\t"
        "movdqa  %%xmm2, 32(%2)\n\t"

        /* j = 0: d0..d4 = h0 * (r0..r4), h0 already in xmm1; pre-stage j=1 loads into xmm5/xmm6 */
        "movdqa  %%xmm1, %%xmm0\n\t"
        "movdqa  %%xmm1, %%xmm2\n\t"
        "movdqa  %%xmm1, %%xmm3\n\t"
        "movdqa  %%xmm1, %%xmm4\n\t"
        "pmuludq -16(%3), %%xmm0\n\t"   /* d0 = h0 * r0 */
        "movdqa  112(%3), %%xmm5\n\t"   /* j=1: load s4 */
        "pmuludq   0(%3), %%xmm1\n\t"   /* d1 = h0 * r1 */
        "movdqa  -16(%3), %%xmm6\n\t"   /* j=1: load r0 */
        "pmuludq  16(%3), %%xmm2\n\t"   /* d2 = h0 * r2 */
        "movdqa    0(%3), %%xmm7\n\t"   /* j=1: load r1 */
        "pmuludq  32(%3), %%xmm3\n\t"   /* d3 = h0 * r3 */
        "pmuludq  48(%3), %%xmm4\n\t"   /* d4 = h0 * r4 */

        /* 3-temp rotating pipeline (xmm5 -> xmm6 -> xmm7) across j=1..4:
         * j = 1: h1 * (s4, r0, r1, r2, r3) */
        "pmuludq  16(%2), %%xmm5\n\t"   /* s4 * h1 */
        "pmuludq  16(%2), %%xmm6\n\t"   /* r0 * h1 */
        "pmuludq  16(%2), %%xmm7\n\t"   /* r1 * h1 */
        "paddq   %%xmm5, %%xmm0\n\t"
        "movdqa   16(%3), %%xmm5\n\t"   /* r2 */
        "paddq   %%xmm6, %%xmm1\n\t"
        "movdqa   32(%3), %%xmm6\n\t"   /* r3 */
        "pmuludq  16(%2), %%xmm5\n\t"   /* r2 * h1 */
        "paddq   %%xmm7, %%xmm2\n\t"
        "movdqa   96(%3), %%xmm7\n\t"   /* j=2: s3 */
        "pmuludq  16(%2), %%xmm6\n\t"   /* r3 * h1 */
        /* j = 2: h2 * (s3, s4, r0, r1, r2) */
        "pmuludq  32(%2), %%xmm7\n\t"   /* s3 * h2 */
        "paddq   %%xmm5, %%xmm3\n\t"
        "movdqa  112(%3), %%xmm5\n\t"   /* s4 */
        "paddq   %%xmm6, %%xmm4\n\t"
        "movdqa  -16(%3), %%xmm6\n\t"   /* r0 */
        "pmuludq  32(%2), %%xmm5\n\t"   /* s4 * h2 */
        "paddq   %%xmm7, %%xmm0\n\t"
        "movdqa    0(%3), %%xmm7\n\t"   /* r1 */
        "pmuludq  32(%2), %%xmm6\n\t"   /* r0 * h2 */
        "paddq   %%xmm5, %%xmm1\n\t"
        "movdqa   16(%3), %%xmm5\n\t"   /* r2 */
        "pmuludq  32(%2), %%xmm7\n\t"   /* r1 * h2 */
        "paddq   %%xmm6, %%xmm2\n\t"
        "movdqa   80(%3), %%xmm6\n\t"   /* j=3: s2 */
        "pmuludq  32(%2), %%xmm5\n\t"   /* r2 * h2 */
        /* j = 3: h3 * (s2, s3, s4, r0, r1) */
        "pmuludq  48(%2), %%xmm6\n\t"   /* s2 * h3 */
        "paddq   %%xmm7, %%xmm3\n\t"
        "movdqa   96(%3), %%xmm7\n\t"   /* s3 */
        "paddq   %%xmm5, %%xmm4\n\t"
        "movdqa  112(%3), %%xmm5\n\t"   /* s4 */
        "pmuludq  48(%2), %%xmm7\n\t"   /* s3 * h3 */
        "paddq   %%xmm6, %%xmm0\n\t"
        "movdqa  -16(%3), %%xmm6\n\t"   /* r0 */
        "pmuludq  48(%2), %%xmm5\n\t"   /* s4 * h3 */
        "paddq   %%xmm7, %%xmm1\n\t"
        "movdqa    0(%3), %%xmm7\n\t"   /* r1 */
        "pmuludq  48(%2), %%xmm6\n\t"   /* r0 * h3 */
        "paddq   %%xmm5, %%xmm2\n\t"
        "movdqa   64(%3), %%xmm5\n\t"   /* j=4: s1 */
        "pmuludq  48(%2), %%xmm7\n\t"   /* r1 * h3 */
        /* j = 4: h4 * (s1, s2, s3, s4, r0) */
        "pmuludq  64(%2), %%xmm5\n\t"   /* s1 * h4 */
        "paddq   %%xmm6, %%xmm3\n\t"
        "movdqa   80(%3), %%xmm6\n\t"   /* s2 */
        "paddq   %%xmm7, %%xmm4\n\t"
        "movdqa   96(%3), %%xmm7\n\t"   /* s3 */
        "pmuludq  64(%2), %%xmm6\n\t"   /* s2 * h4 */
        "paddq   %%xmm5, %%xmm0\n\t"
        "movdqa  112(%3), %%xmm5\n\t"   /* s4 */
        "pmuludq  64(%2), %%xmm7\n\t"   /* s3 * h4 */
        "paddq   %%xmm6, %%xmm1\n\t"
        "movdqa  -16(%3), %%xmm6\n\t"   /* r0 */
        "pmuludq  64(%2), %%xmm5\n\t"   /* s4 * h4 */
        "paddq   %%xmm7, %%xmm2\n\t"
        "movdqa   80(%2), %%xmm7\n\t"   /* reload mask26 early for carry chain */
        "pmuludq  64(%2), %%xmm6\n\t"   /* r0 * h4 */
        "paddq   %%xmm5, %%xmm3\n\t"
        "paddq   %%xmm6, %%xmm4\n\t"

        /* Parallel 7-step carry chain (interleaved for in-order Atom):
         * Steps 1 & 2: d0 -> d1, d3 -> d4 */
        "movdqa  %%xmm0, %%xmm5\n\t"
        "movdqa  %%xmm3, %%xmm6\n\t"
        "psrlq   $26, %%xmm5\n\t"
        "psrlq   $26, %%xmm6\n\t"
        "pand    %%xmm7, %%xmm0\n\t"
        "pand    %%xmm7, %%xmm3\n\t"
        "paddq   %%xmm5, %%xmm1\n\t"
        "paddq   %%xmm6, %%xmm4\n\t"

        /* Steps 3 & 4: d1 -> d2, d4 -> d0 (x5) */
        "movdqa  %%xmm1, %%xmm5\n\t"
        "movdqa  %%xmm4, %%xmm6\n\t"
        "psrlq   $26, %%xmm5\n\t"
        "psrlq   $26, %%xmm6\n\t"
        "pand    %%xmm7, %%xmm1\n\t"
        "pand    %%xmm7, %%xmm4\n\t"
        "paddq   %%xmm5, %%xmm2\n\t"
        "paddq   %%xmm6, %%xmm0\n\t"
        "psllq   $2, %%xmm6\n\t"
        "paddq   %%xmm6, %%xmm0\n\t"

        /* Steps 5 & 6: d2 -> d3, d0 -> d1 */
        "movdqa  %%xmm2, %%xmm5\n\t"
        "movdqa  %%xmm0, %%xmm6\n\t"
        "psrlq   $26, %%xmm5\n\t"
        "psrlq   $26, %%xmm6\n\t"
        "pand    %%xmm7, %%xmm2\n\t"
        "pand    %%xmm7, %%xmm0\n\t"
        "paddq   %%xmm5, %%xmm3\n\t"
        "paddq   %%xmm6, %%xmm1\n\t"

        /* Step 7: d3 -> d4 (guarantees all h0..h4 < 2^26 + 52) */
        "movdqa  %%xmm3, %%xmm5\n\t"
        "psrlq   $26, %%xmm5\n\t"
        "pand    %%xmm7, %%xmm3\n\t"
        "paddq   %%xmm5, %%xmm4\n\t"

        /* Store reduced limbs back to st->h[0..4] */
        "movdqa  %%xmm0,  0(%2)\n\t"
        "movdqa  %%xmm1, 16(%2)\n\t"
        "movdqa  %%xmm2, 32(%2)\n\t"
        "movdqa  %%xmm3, 48(%2)\n\t"
        "movdqa  %%xmm4, 64(%2)\n\t"

        "lea     32(%0), %0\n\t"
        "sub     $1, %1\n\t"
        "jnz     1b\n\t"
        : "+r"(in), "+r"(npairs)
        : "r"(st), "r"(rbase)
        : "xmm0", "xmm1", "xmm2", "xmm3", "xmm4", "xmm5", "xmm6", "xmm7", "cc", "memory"
    );
}

/* Compute fully reduced r^2 (all limbs < 2^26) and s2 = 5 * r2[1..4], then populate rt = [r^2, r^2]. */
CP_POLY_FN void cp_poly_prep_r2(struct cp_poly_sse2_r* rt, const uint32_t r[5], const uint32_t s[4])
{
    uint32_t r2[5], c;
    unsigned i;
    cp_poly_mul_scalar(r2, r, r, s);
    /* Propagate r2[1] carry so all r2[0..4] < 2^26 (required for 5*r2 < 2^29 and fixed-point proof). */
    c = r2[1] >> 26; r2[1] &= 0x03ffffffu; r2[2] += c;
    c = r2[2] >> 26; r2[2] &= 0x03ffffffu; r2[3] += c;
    c = r2[3] >> 26; r2[3] &= 0x03ffffffu; r2[4] += c;
    c = r2[4] >> 26; r2[4] &= 0x03ffffffu; r2[0] += c * 5u;
    c = r2[0] >> 26; r2[0] &= 0x03ffffffu; r2[1] += c;
    for (i = 0; i < 5; ++i)
        rt->r[i][0] = rt->r[i][1] = r2[i];
    for (i = 0; i < 4; ++i)
        rt->s[i][0] = rt->s[i][1] = r2[i + 1] * 5u;
    cp_wipe(r2, (unsigned)sizeof(r2));
}

/* Merge 2-lane accumulator st->h into scalar h[0..4] with carry reduction (< 2^26 + 52). */
CP_POLY_FN void cp_poly_merge_lanes(uint32_t h[5], const struct cp_poly_sse2_state* st)
{
    uint32_t c;
    unsigned i;
    for (i = 0; i < 5; ++i)
        h[i] = (uint32_t)(st->h[i][0] + st->h[i][1]);
    c = h[0] >> 26; h[0] &= 0x03ffffffu; h[1] += c;
    c = h[1] >> 26; h[1] &= 0x03ffffffu; h[2] += c;
    c = h[2] >> 26; h[2] &= 0x03ffffffu; h[3] += c;
    c = h[3] >> 26; h[3] &= 0x03ffffffu; h[4] += c;
    c = h[4] >> 26; h[4] &= 0x03ffffffu; h[0] += c * 5u;
    c = h[0] >> 26; h[0] &= 0x03ffffffu; h[1] += c;
}

/* Run `npairs` pairs in 2-lane SSE2 using a single rt workspace (switches lane 1 to [r, s] for the final pair). */
CP_POLY_FN void cp_poly_run_sse2_pairs(struct cp_poly_sse2_state* st, struct cp_poly_sse2_r* rt,
                                       const uint32_t r[5], const uint32_t s[4],
                                       const unsigned char* m, size_t npairs)
{
    unsigned i;
    if (npairs > 1)
        cp_poly_pairs_sse2(st, rt, m, npairs - 1);
    for (i = 0; i < 5; ++i)
        rt->r[i][1] = r[i];
    for (i = 0; i < 4; ++i)
        rt->s[i][1] = s[i];
    cp_poly_pairs_sse2(st, rt, m + (npairs - 1) * 32u, 1);
}

#endif /* CP_SIMD */

/* Explicit scalar one-shot MAC (for differential testing and non-SSE2 fallback). */
CP_POLY_FN void cp_poly1305_scalar_mac(const unsigned char key[32], const unsigned char* msg, size_t msgn,
                                       unsigned char tag[16])
{
    uint32_t h[5] = {0, 0, 0, 0, 0}, r[5], s[4];
    cp_poly_clamp_r(key, r, s);
    while (msgn >= 16u) {
        cp_poly_block_scalar(h, r, s, msg, 0x01000000u);
        msg += 16;
        msgn -= 16;
    }
    if (msgn) {
        unsigned char pad[16];
        memset(pad, 0, sizeof(pad));
        memcpy(pad, msg, msgn);
        pad[msgn] = 1u;
        cp_poly_block_scalar(h, r, s, pad, 0u);
    }
    cp_poly_finish(h, key + 16, tag);
    cp_wipe(h, (unsigned)sizeof(h));
    cp_wipe(r, (unsigned)sizeof(r));
    cp_wipe(s, (unsigned)sizeof(s));
}

/* Explicit scalar one-shot RFC 8439 AEAD Poly1305. */
CP_POLY_FN void cp_poly1305_scalar_aead(const unsigned char key[32], const unsigned char* aad, size_t aadn,
                                        const unsigned char* msg, size_t msgn, unsigned char tag[16])
{
    uint32_t h[5] = {0, 0, 0, 0, 0}, r[5], s[4];
    unsigned char lens[16];
    cp_poly_clamp_r(key, r, s);
    if (aadn)
        cp_poly_aead_chunk_scalar(h, r, s, aad, aadn);
    if (msgn)
        cp_poly_aead_chunk_scalar(h, r, s, msg, msgn);
    cp_poly_store64le(lens + 0, (uint64_t)aadn);
    cp_poly_store64le(lens + 8, (uint64_t)msgn);
    cp_poly_block_scalar(h, r, s, lens, 0x01000000u);
    cp_poly_finish(h, key + 16, tag);
    cp_wipe(h, (unsigned)sizeof(h));
    cp_wipe(r, (unsigned)sizeof(r));
    cp_wipe(s, (unsigned)sizeof(s));
}

/* One-shot raw single-buffer Poly1305 (2-lane SSE2 when above threshold and cp_simd_sse2(), else lean scalar). */
CP_POLY_FN void cp_poly1305_sse2_mac(const unsigned char key[32], const unsigned char* msg, size_t msgn,
                                     unsigned char tag[16])
{
#if defined(CP_SIMD)
    const size_t nblocks = msgn >> 4;
    if (nblocks >= CP_POLY_SSE2_MIN_BLOCKS && cp_simd_sse2()) {
        uint32_t h[5] = {0, 0, 0, 0, 0}, r[5], s[4];
        unsigned char raw[sizeof(struct cp_poly_sse2_state) + sizeof(struct cp_poly_sse2_r) + 16];
        uintptr_t p = ((uintptr_t)raw + 15u) & ~(uintptr_t)15u;
        struct cp_poly_sse2_state* st = (struct cp_poly_sse2_state*)p;
        struct cp_poly_sse2_r* rt = (struct cp_poly_sse2_r*)(st + 1);
        const size_t npairs = nblocks >> 1;
        unsigned i;

        cp_poly_clamp_r(key, r, s);
        cp_poly_prep_r2(rt, r, s);
        for (i = 0; i < 5; ++i)
            st->h[i][0] = st->h[i][1] = 0;
        st->mask26[0] = st->mask26[1] = 0x03ffffffu;
        st->hibit[0] = st->hibit[1] = 0x01000000u;

        cp_poly_run_sse2_pairs(st, rt, r, s, msg, npairs);
        cp_poly_merge_lanes(h, st);

        cp_wipe(st->h, (unsigned)sizeof(st->h));
        cp_wipe(rt, (unsigned)sizeof(*rt));

        msg += npairs * 32u;
        msgn -= npairs * 32u;
        if (msgn >= 16u) {
            cp_poly_block_scalar(h, r, s, msg, 0x01000000u);
            msg += 16;
            msgn -= 16;
        }
        if (msgn) {
            unsigned char pad[16];
            memset(pad, 0, sizeof(pad));
            memcpy(pad, msg, msgn);
            pad[msgn] = 1u;
            cp_poly_block_scalar(h, r, s, pad, 0u);
        }
        cp_poly_finish(h, key + 16, tag);
        cp_wipe(h, (unsigned)sizeof(h));
        cp_wipe(r, (unsigned)sizeof(r));
        cp_wipe(s, (unsigned)sizeof(s));
        return;
    }
#endif
    cp_poly1305_scalar_mac(key, msg, msgn, tag);
}

/* One-shot RFC 8439 AEAD Poly1305: MAC(aad || pad16 || msg || pad16 || le64(aadn) || le64(msgn)).
 * Small messages bypass SIMD workspace setup/wipe completely; 32-byte-aligned AAD (e.g. 128 B screen header)
 * streams continuously into msg through a single 2-lane workspace, one r^2 setup, one merge, and one wipe. */
CP_POLY_FN void cp_poly1305_sse2_aead(const unsigned char key[32], const unsigned char* aad, size_t aadn,
                                      const unsigned char* msg, size_t msgn, unsigned char tag[16])
{
#if defined(CP_SIMD)
    const size_t orig_msgn = msgn;
    const size_t aad_blks = aadn >> 4;
    const size_t msg_blks = msgn >> 4;
    const size_t msg_pairs = msg_blks >> 1;
    const int aad_aligned = (aadn & 31u) == 0;
    if ((aad_blks + msg_blks) >= CP_POLY_SSE2_MIN_BLOCKS && (msg_pairs >= 1 || (aad_aligned && aadn >= 64u)) &&
        cp_simd_sse2()) {
        uint32_t h[5] = {0, 0, 0, 0, 0}, r[5], s[4];
        unsigned char raw[sizeof(struct cp_poly_sse2_state) + sizeof(struct cp_poly_sse2_r) + 16];
        uintptr_t p = ((uintptr_t)raw + 15u) & ~(uintptr_t)15u;
        struct cp_poly_sse2_state* st = (struct cp_poly_sse2_state*)p;
        struct cp_poly_sse2_r* rt = (struct cp_poly_sse2_r*)(st + 1);
        unsigned char lens[16];
        unsigned i;

        cp_poly_clamp_r(key, r, s);
        cp_poly_prep_r2(rt, r, s);
        st->mask26[0] = st->mask26[1] = 0x03ffffffu;
        st->hibit[0] = st->hibit[1] = 0x01000000u;

        if (aad_aligned) {
            /* Fast path (e.g. CarPlay screen 128 B AAD + frame): stream AAD and msg continuously in 2 lanes. */
            for (i = 0; i < 5; ++i)
                st->h[i][0] = st->h[i][1] = 0;
            if (msg_pairs >= 1) {
                if (aadn)
                    cp_poly_pairs_sse2(st, rt, aad, aadn >> 5);
                cp_poly_run_sse2_pairs(st, rt, r, s, msg, msg_pairs);
                msg += msg_pairs * 32u;
                msgn -= msg_pairs * 32u;
            } else {
                cp_poly_run_sse2_pairs(st, rt, r, s, aad, aadn >> 5);
            }
            cp_poly_merge_lanes(h, st);
        } else {
            /* Non-32-byte-multiple AAD (e.g. 2 B control, 8 B audio, 12 B RFC): scalar AAD, then 2-lane SSE2 msg. */
            cp_poly_aead_chunk_scalar(h, r, s, aad, aadn);
            for (i = 0; i < 5; ++i) {
                st->h[i][0] = h[i];
                st->h[i][1] = 0;
            }
            cp_poly_run_sse2_pairs(st, rt, r, s, msg, msg_pairs);
            cp_poly_merge_lanes(h, st);
            msg += msg_pairs * 32u;
            msgn -= msg_pairs * 32u;
        }

        cp_wipe(st->h, (unsigned)sizeof(st->h));
        cp_wipe(rt, (unsigned)sizeof(*rt));

        if (msgn)
            cp_poly_aead_chunk_scalar(h, r, s, msg, msgn);
        cp_poly_store64le(lens + 0, (uint64_t)aadn);
        cp_poly_store64le(lens + 8, (uint64_t)orig_msgn);
        cp_poly_block_scalar(h, r, s, lens, 0x01000000u);
        cp_poly_finish(h, key + 16, tag);
        cp_wipe(h, (unsigned)sizeof(h));
        cp_wipe(r, (unsigned)sizeof(r));
        cp_wipe(s, (unsigned)sizeof(s));
        return;
    }
#endif
    cp_poly1305_scalar_aead(key, aad, aadn, msg, msgn, tag);
}

#endif /* NBT_CARPLAY_CP_POLY1305_SSE2_H */
