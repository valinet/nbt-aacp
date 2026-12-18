/* nbt_carplay: ChaCha20 (RFC 8439) in SSE2, for cp_crypto.c's AEAD. SPDX-License-Identifier: GPL-3.0-only
 *
 * The state of a block as four rows of four words (a b c d) in four XMM registers: a column round works on the four
 * columns at once, the diagonal round after pshufd turned rows b c d by one, two and three words (and back).
 * Rotations: by 16 with pshuflw + pshufhw, by 12, 8 and 7 with two shifts and an or (SSSE3's pshufb is no faster on
 * the NBT's Atom, and SSE2 is all this needs). Two blocks at a time, their instructions interleaved: the Atom executes
 * in order, two independent chains pair up (llvm-mca, Atom: 5.4 cycles a byte against 6.7 one block at a time and
 * 18.3 for Mbed TLS's C; 2026-12-18 pair review, where the one-block and inline-assembly variants lost).
 *
 * cp_chacha20_sse2(out, in, n, key, nonce, counter): out = in XOR the key stream of (key, nonce) from block `counter`
 * on (32-bit block counter, RFC 8439 2.4), n bytes, any alignment; out == in allowed, other overlaps not. The partial
 * last block goes through a stack copy of its key stream, wiped. The same bytes as Mbed TLS's mbedtls_chacha20_crypt
 * (test_aead_host.c checks every length 0..1100 and five counters). Only after cp_simd_sse2() said 1. */
#ifndef NBT_CARPLAY_CP_CHACHA20_SSE2_H
#define NBT_CARPLAY_CP_CHACHA20_SSE2_H

#include <string.h>
#include "cp_simd.h"

#if defined(CP_SIMD)

#define CP_CC_ROTL(v, n) (CP_SLL32((v), (n)) | CP_SRL32((v), 32 - (n)))
#define CP_CC_ROT16(v) CP_SHUFHI16(CP_SHUFLO16((v), 0xb1), 0xb1)
#define CP_CC_HALF(a, b, c, d)  \
    do {                        \
        a += b;                 \
        d ^= a;                 \
        d = CP_CC_ROT16(d);     \
        c += d;                 \
        b ^= c;                 \
        b = CP_CC_ROTL(b, 12);  \
        a += b;                 \
        d ^= a;                 \
        d = CP_CC_ROTL(d, 8);   \
        c += d;                 \
        b ^= c;                 \
        b = CP_CC_ROTL(b, 7);   \
    } while (0)
#define CP_CC_DOUBLE(a, b, c, d)    \
    do {                            \
        CP_CC_HALF(a, b, c, d);     \
        b = CP_SHUF32(b, 0x39);     \
        c = CP_SHUF32(c, 0x4e);     \
        d = CP_SHUF32(d, 0x93);     \
        CP_CC_HALF(a, b, c, d);     \
        b = CP_SHUF32(b, 0x93);     \
        c = CP_SHUF32(c, 0x4e);     \
        d = CP_SHUF32(d, 0x39);     \
    } while (0)
/* the same for two blocks (a b c d and e f g h), statement by statement */
#define CP_CC_HALF2(a, b, c, d, e, f, g, h)        \
    do {                                           \
        a += b;                                    \
        e += f;                                    \
        d ^= a;                                    \
        h ^= e;                                    \
        d = CP_CC_ROT16(d);                        \
        h = CP_CC_ROT16(h);                        \
        c += d;                                    \
        g += h;                                    \
        b ^= c;                                    \
        f ^= g;                                    \
        b = CP_CC_ROTL(b, 12);                     \
        f = CP_CC_ROTL(f, 12);                     \
        a += b;                                    \
        e += f;                                    \
        d ^= a;                                    \
        h ^= e;                                    \
        d = CP_CC_ROTL(d, 8);                      \
        h = CP_CC_ROTL(h, 8);                      \
        c += d;                                    \
        g += h;                                    \
        b ^= c;                                    \
        f ^= g;                                    \
        b = CP_CC_ROTL(b, 7);                      \
        f = CP_CC_ROTL(f, 7);                      \
    } while (0)
#define CP_CC_DOUBLE2(a, b, c, d, e, f, g, h)      \
    do {                                           \
        CP_CC_HALF2(a, b, c, d, e, f, g, h);       \
        b = CP_SHUF32(b, 0x39);                    \
        f = CP_SHUF32(f, 0x39);                    \
        c = CP_SHUF32(c, 0x4e);                    \
        g = CP_SHUF32(g, 0x4e);                    \
        d = CP_SHUF32(d, 0x93);                    \
        h = CP_SHUF32(h, 0x93);                    \
        CP_CC_HALF2(a, b, c, d, e, f, g, h);       \
        b = CP_SHUF32(b, 0x93);                    \
        f = CP_SHUF32(f, 0x93);                    \
        c = CP_SHUF32(c, 0x4e);                    \
        g = CP_SHUF32(g, 0x4e);                    \
        d = CP_SHUF32(d, 0x39);                    \
        h = CP_SHUF32(h, 0x39);                    \
    } while (0)

/* 64 bytes of in XOR the block (a b c d) to out; or, with fewer than 64 left, the first n */
#define CP_CC_OUT(A_, B_, C_, D_, IN_, OUT_, N_)                         \
    do {                                                                 \
        if ((N_) >= 64) {                                                \
            CP_STOREU((OUT_), CP_LOADU(IN_) ^ (A_));                     \
            CP_STOREU((OUT_) + 16, CP_LOADU((IN_) + 16) ^ (B_));         \
            CP_STOREU((OUT_) + 32, CP_LOADU((IN_) + 32) ^ (C_));         \
            CP_STOREU((OUT_) + 48, CP_LOADU((IN_) + 48) ^ (D_));         \
        } else {                                                         \
            unsigned char ks_[64];                                       \
            unsigned j_;                                                 \
            CP_STOREU(ks_, (A_));                                        \
            CP_STOREU(ks_ + 16, (B_));                                   \
            CP_STOREU(ks_ + 32, (C_));                                   \
            CP_STOREU(ks_ + 48, (D_));                                   \
            for (j_ = 0; j_ < (N_); ++j_)                                \
                (OUT_)[j_] = (unsigned char)((IN_)[j_] ^ ks_[j_]);       \
            cp_wipe(ks_, sizeof(ks_));                                   \
        }                                                                \
    } while (0)

/* the rows of the initial state: the constant, the key, block counter (little endian) and nonce */
#define CP_CC_SETUP(key, nonce, counter)                                           \
    const cp_v4si k0 = {0x61707865, 0x3320646e, 0x79622d32, 0x6b206574};           \
    const cp_v4si k1 = CP_LOADU(key), k2 = CP_LOADU((key) + 16);                   \
    const cp_v4si one = {1, 0, 0, 0};                                              \
    cp_v4si k3;                                                                    \
    do {                                                                           \
        unsigned char r_[16];                                                      \
        r_[0] = (unsigned char)(counter);                                          \
        r_[1] = (unsigned char)((counter) >> 8);                                   \
        r_[2] = (unsigned char)((counter) >> 16);                                  \
        r_[3] = (unsigned char)((counter) >> 24);                                  \
        memcpy(r_ + 4, (nonce), 12);                                               \
        k3 = CP_LOADU(r_);                                                         \
    } while (0)

CP_SSE2_FN void cp_chacha20_sse2(unsigned char* out, const unsigned char* in, unsigned n, const unsigned char key[32],
                                 const unsigned char nonce[12], unsigned counter)
{
    CP_CC_SETUP(key, nonce, counter);
    while (n > 64) {   /* two blocks (the second may be partial) */
        const cp_v4si k3b = k3 + one;
        cp_v4si a = k0, b = k1, c = k2, d = k3, e = k0, f = k1, g = k2, h = k3b;
        int i;
        for (i = 0; i < 10; ++i)
            CP_CC_DOUBLE2(a, b, c, d, e, f, g, h);
        a += k0;
        b += k1;
        c += k2;
        d += k3;
        CP_CC_OUT(a, b, c, d, in, out, 64u);
        e += k0;
        f += k1;
        g += k2;
        h += k3b;
        CP_CC_OUT(e, f, g, h, in + 64, out + 64, n - 64);
        if (n <= 128)
            return;
        k3 = k3b + one;
        in += 128;
        out += 128;
        n -= 128;
    }
    if (n) {   /* one block left (1 to 64 bytes) */
        cp_v4si a = k0, b = k1, c = k2, d = k3;
        int i;
        for (i = 0; i < 10; ++i)
            CP_CC_DOUBLE(a, b, c, d);
        a += k0;
        b += k1;
        c += k2;
        d += k3;
        CP_CC_OUT(a, b, c, d, in, out, n);
    }
}

#endif /* CP_SIMD */
#endif
