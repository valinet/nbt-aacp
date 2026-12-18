/* nbt_carplay host test: the AEAD of the screen, sound and control streams (ChaCha20-Poly1305, RFC 8439, cp_crypto.c):
 * byte for byte what Mbed TLS gives, and how fast. SPDX-License-Identifier: GPL-3.0-only
 *
 *   python3 scripts/aead_host_test.py      (Mbed TLS 3.6.7 and Monocypher 4.0.2 as build_all.py takes them; builds, runs)
 * or by hand, with Mbed TLS 3.6.7 built in M (QNX configuration) and Monocypher 4.0.2 in MC:
 *   cc -std=gnu99 -O2 -Wall -Wextra -Isrc/carplay -I$M/include -I$MC/src -I$MC/src/optional \
 *      src/carplay/test_aead_host.c $MC/src/monocypher.c $MC/src/optional/monocypher-ed25519.c \
 *      $M/library/libmbedcrypto.a -o test_aead
 *   ./test_aead [quick | bench]      (exit 0 = every check passed; quick: no figures, bench: only figures)
 *
 * The reference is ref_open / ref_seal below: cp_crypto.c's aead_open / aead_seal as they were on 2026-12-18 (Mbed TLS),
 * kept here word for word. cp_crypto.c's aead_open / aead_seal both ways (g_cp_simd 0: Mbed TLS; g_cp_simd 1: the SSE2
 * kernels, where the host has SSE2), and for the figures the SSE2 AEAD with block 0 on its own, must give the same
 * return value and the same bytes in the whole output buffer, and leave every byte around it alone:
 *   RFC 8439 2.8.2 (the AEAD vector) and A.3 (Poly1305's edge cases, Mbed TLS's Poly1305 and cp_poly1305_sse2.h's,
 *   SSE2 and scalar), Mbed TLS's own self tests (RFC 8439 vectors) so the reference is known good;
 *   seal and open of every length 0..1100 and large ones up to 8 MB (cp_screen.c's limit), additional data of 0, 2, 8,
 *   12, 128 bytes (pairing, control, sound, screen) and others, input and output at every alignment, seal and open in place;
 *   a wrong tag, ciphertext, additional data or key: -1 and the output zeroed (Mbed TLS zeroes it); fewer than 16
 *   bytes: -1 and the output untouched;
 *   ChaCha20 alone against mbedtls_chacha20_crypt (every length, several counters), Poly1305 alone against
 *   mbedtls_poly1305_mac (every length 0..2100, worst-case carries);
 *   32-bit x86: the kernels and aead_open / aead_seal called with the stack on 4, 8 and 12 bytes past 16 (QNX does not
 *   promise 16; the kernels align their own: force_align_arg_pointer). Build with -mincoming-stack-boundary=4 for a
 *   compiler that, like QNX's, counts on 16. Wine and Rosetta do not fault on a misaligned movdqa: on a real x86 CPU,
 *   test_simd_stack_i386.c (scripts/aead_host_test.py --stack-i386) is the check that bites.
 * The figures: MB/s of open and seal by message size (64 bytes with 128 of additional data, wired sound's 1408 with
 * 8, 32 KB and a 200 KB key frame with 128), ChaCha20 and Poly1305 alone, and one second of a 16 Mbit/s screen stream
 * (59 frames of 18..45 KB and a 200 KB key frame, 128-byte header as additional data; with the Annex B step of
 * cp_screen.c) and of wired CarPlay sound (136 packets of 1408 bytes, 8 bytes of additional data). Host time, not the
 * car's.
 */
#include "cp_crypto.c"
#include "cp_annexb.h"
#include "cp_poly1305_sse2.h"   /* (cp_crypto.c has it on x86 only; its scalar Poly1305 is tested everywhere) */
#include "mbedtls/chacha20.h"
#include "mbedtls/poly1305.h"

#include <stdlib.h>
#if defined(_WIN32)
#include <windows.h>
#else
#include <time.h>
#endif

/* ---- what cp_crypto.c takes from the rest of nbt_carplay ---- */

static unsigned long long g_rng = 0x9e3779b97f4a7c15ull;

static unsigned rnd(void)
{
    g_rng ^= g_rng << 13;
    g_rng ^= g_rng >> 7;
    g_rng ^= g_rng << 17;
    return (unsigned)(g_rng >> 16);
}

void cp_random(void* out, size_t n)
{
    unsigned char* b = (unsigned char*)out;
    while (n--)
        *b++ = (unsigned char)rnd();
}

void put64le(unsigned char* p, unsigned long long v)
{
    int i;
    for (i = 0; i < 8; ++i)
        p[i] = (unsigned char)(v >> (8 * i));
}

/* ---- the reference: aead_open / aead_seal of 2026-12-18, word for word ---- */

static int ref_seal(const unsigned char key[32], const unsigned char nonce[12], const unsigned char* aad, unsigned aadn,
                    const unsigned char* in, unsigned n, unsigned char* out)
{
    mbedtls_chachapoly_context c;
    int r;
    mbedtls_chachapoly_init(&c);
    r = mbedtls_chachapoly_setkey(&c, key);
    if (!r)
        r = mbedtls_chachapoly_encrypt_and_tag(&c, n, nonce, aad, aadn, in, out, out + n);
    mbedtls_chachapoly_free(&c);
    return r ? -1 : 0;
}

static int ref_open(const unsigned char key[32], const unsigned char nonce[12], const unsigned char* aad, unsigned aadn,
                    const unsigned char* in, unsigned n, unsigned char* out)
{
    mbedtls_chachapoly_context c;
    int r;
    if (n < 16)
        return -1;
    mbedtls_chachapoly_init(&c);
    r = mbedtls_chachapoly_setkey(&c, key);
    if (!r)
        r = mbedtls_chachapoly_auth_decrypt(&c, n - 16, nonce, aad, aadn, in + n - 16, in, out);
    mbedtls_chachapoly_free(&c);
    return r ? -1 : 0;
}

typedef void (*chacha_fn)(unsigned char* out, const unsigned char* in, unsigned n, const unsigned char key[32],
                          const unsigned char nonce[12], unsigned counter);
typedef int (*aead_fn)(const unsigned char key[32], const unsigned char nonce[12], const unsigned char* aad,
                       unsigned aadn, const unsigned char* in, unsigned n, unsigned char* out);

/* ChaCha20 of Mbed TLS with the kernels' signature */
static void chacha_mbed(unsigned char* out, const unsigned char* in, unsigned n, const unsigned char key[32],
                        const unsigned char nonce[12], unsigned counter)
{
    mbedtls_chacha20_crypt(key, nonce, counter, n, in, out);
}

/* ---- the implementations under test ---- */

struct impl {
    const char* name;
    aead_fn open, seal;
    int simd;   /* g_cp_simd while it runs: 0, 1, or -1 as the host is */
};

static struct impl g_impls[12];
static unsigned g_nimpls;

static void add_impl(const char* name, aead_fn open, aead_fn seal, int simd)
{
    g_impls[g_nimpls].name = name;
    g_impls[g_nimpls].open = open;
    g_impls[g_nimpls].seal = seal;
    g_impls[g_nimpls].simd = simd;
    ++g_nimpls;
}

static void use_impl(const struct impl* im)
{
    g_cp_simd = im->simd;
    if (im->simd < 0)
        cp_simd_sse2();
}

/* ---- checks ---- */

static int g_failed, g_checks;

static void check(int ok, const char* what)
{
    ++g_checks;
    if (!ok)
        ++g_failed;
    printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
}

static unsigned hex(unsigned char* out, const char* h)
{
    unsigned n = 0;
    while (h[0] && h[1]) {
        unsigned v;
        if (h[0] == ' ') {
            ++h;
            continue;
        }
        sscanf(h, "%2x", &v);
        out[n++] = (unsigned char)v;
        h += 2;
    }
    return n;
}

#define GUARD 64   /* bytes checked untouched before and after every output */

/* one buffer with guards: p points GUARD + off bytes in */
struct gbuf {
    unsigned char* base;
    unsigned char* p;
    unsigned size;   /* usable bytes at p */
};

static void gb_alloc(struct gbuf* g, unsigned size, unsigned off)
{
    g->base = (unsigned char*)malloc(size + 2 * GUARD + 16);
    g->p = g->base + GUARD + off;
    g->size = size;
    memset(g->base, 0xa5, size + 2 * GUARD + 16);
}

/* the guards are untouched (everything outside p[0..used)) */
static int gb_guards(const struct gbuf* g, unsigned used)
{
    const unsigned char* e = g->base + g->size + 2 * GUARD + 16;
    const unsigned char* b;
    for (b = g->base; b < g->p; ++b)
        if (*b != 0xa5)
            return 0;
    for (b = g->p + used; b < e; ++b)
        if (*b != 0xa5)
            return 0;
    return 1;
}

static void gb_free(struct gbuf* g)
{
    free(g->base);
}

/* RFC 8439 2.8.2 */
static void test_rfc_aead(void)
{
    unsigned char key[32], nonce[12], aad[12], pt[114], ct[114 + 16], out[114 + 16];
    char what[160];
    unsigned i;
    hex(key, "808182838485868788898a8b8c8d8e8f909192939495969798999a9b9c9d9e9f");
    hex(nonce, "070000004041424344454647");
    hex(aad, "50515253c0c1c2c3c4c5c6c7");
    memcpy(pt, "Ladies and Gentlemen of the class of '99: If I could offer you only one tip for the future, "
               "sunscreen would be it.", 114);
    hex(ct, "d31a8d34648e60db7b86afbc53ef7ec2a4aded51296e08fea9e2b5a736ee62d63dbea45e8ca9671282fafb69da92728b"
            "1a71de0a9e060b2905d6a5b67ecd3b3692ddbd7f2d778b8c9803aee328091b58fab324e4fad675945585808b4831d7bc"
            "3ff4def08e4b7a9de576d26586cec64b6116"
            "1ae10b594f09e26a7e902ecbd0600691");
    for (i = 0; i < g_nimpls; ++i) {
        use_impl(&g_impls[i]);
        memset(out, 0, sizeof(out));
        snprintf(what, sizeof(what), "%s: RFC 8439 2.8.2 seal", g_impls[i].name);
        check(g_impls[i].seal(key, nonce, aad, 12, pt, 114, out) == 0 && !memcmp(out, ct, sizeof(ct)), what);
        memset(out, 0, sizeof(out));
        snprintf(what, sizeof(what), "%s: RFC 8439 2.8.2 open", g_impls[i].name);
        check(g_impls[i].open(key, nonce, aad, 12, ct, sizeof(ct), out) == 0 && !memcmp(out, pt, 114), what);
    }
}

/* RFC 8439 A.3: Poly1305's edge cases (key = r | s), against Mbed TLS's Poly1305 (the kernels' reference) */
static const char* const POLY_TEXT_IETF =
    "Any submission to the IETF intended by the Contributor for publication as all or part of an IETF Internet-Draft "
    "or RFC and any statement made within the context of an IETF activity is considered an \"IETF Contribution\". "
    "Such statements include oral statements in IETF sessions, as well as written and electronic communications made "
    "at any time or place, which are addressed to";
static const char* const POLY_TEXT_JABBER =
    "'Twas brillig, and the slithy toves\nDid gyre and gimble in the wabe:\nAll mimsy were the borogoves,\n"
    "And the mome raths outgrabe.";

struct poly_vector {
    const char *key, *msg_hex, *tag;
    const char* text;
};

static const struct poly_vector POLY_A3[] = {
    {"0000000000000000000000000000000000000000000000000000000000000000",
     "00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000"
     "000000000000000000",
     "00000000000000000000000000000000", 0},
    {"0000000000000000000000000000000036e5f6b5c5e06070f0efca96227a863e", 0, "36e5f6b5c5e06070f0efca96227a863e", 0},
    {"36e5f6b5c5e06070f0efca96227a863e00000000000000000000000000000000", 0, "f3477e7cd95417af89a6b8794c310cf0", 0},
    {"1c9240a5eb55d38af333888604f6b5f0473917c1402b80099dca5cbc207075c0", 0, "4541669a7eaaee61e708dc7cbcc5eb62", 0},
    {"0200000000000000000000000000000000000000000000000000000000000000", "ffffffffffffffffffffffffffffffff",
     "03000000000000000000000000000000", 0},
    {"02000000000000000000000000000000ffffffffffffffffffffffffffffffff", "02000000000000000000000000000000",
     "03000000000000000000000000000000", 0},
    {"0100000000000000000000000000000000000000000000000000000000000000",
     "fffffffffffffffffffffffffffffffff0ffffffffffffffffffffffffffffff11000000000000000000000000000000",
     "05000000000000000000000000000000", 0},
    {"0100000000000000000000000000000000000000000000000000000000000000",
     "fffffffffffffffffffffffffffffffffbfefefefefefefefefefefefefefefe01010101010101010101010101010101",
     "00000000000000000000000000000000", 0},
    {"0200000000000000000000000000000000000000000000000000000000000000", "fdffffffffffffffffffffffffffffff",
     "faffffffffffffffffffffffffffffff", 0},
    {"0100000000000000040000000000000000000000000000000000000000000000",
     "e33594d7505e43b900000000000000003394d7505e4379cd0100000000000000"
     "0000000000000000000000000000000001000000000000000000000000000000",
     "14000000000000005500000000000000", 0},
    {"0100000000000000040000000000000000000000000000000000000000000000",
     "e33594d7505e43b900000000000000003394d7505e4379cd010000000000000000000000000000000000000000000000",
     "13000000000000000000000000000000", 0},
};

typedef void (*poly_fn)(unsigned char mac[16], const unsigned char key[32], const unsigned char* m, unsigned n);

static void poly_mbed(unsigned char mac[16], const unsigned char key[32], const unsigned char* m, unsigned n)
{
    mbedtls_poly1305_mac(key, m, n, mac);
}

static void test_poly_a3(const char* name, poly_fn poly)
{
    unsigned i, ok = 1;
    char what[120];
    for (i = 0; i < sizeof(POLY_A3) / sizeof(POLY_A3[0]); ++i) {
        unsigned char key[32], msg[512], tag[16], mac[16];
        unsigned n;
        const char* text = i == 1 || i == 2 ? POLY_TEXT_IETF : i == 3 ? POLY_TEXT_JABBER : 0;
        hex(key, POLY_A3[i].key);
        hex(tag, POLY_A3[i].tag);
        if (text) {
            n = (unsigned)strlen(text);
            memcpy(msg, text, n);
        } else {
            n = hex(msg, POLY_A3[i].msg_hex);
        }
        memset(mac, 0x5a, sizeof(mac));
        poly(mac, key, msg, n);
        if (memcmp(mac, tag, 16)) {
            printf("      %s: A.3 vector #%u wrong\n", name, i + 1);
            ok = 0;
        }
    }
    snprintf(what, sizeof(what), "%s: RFC 8439 A.3 Poly1305 vectors #1..#11", name);
    check(ok, what);
}

/* every implementation against the reference: one message */
static unsigned g_diff_cases, g_diff_bad;

static void diff_one(const struct impl* im, unsigned n, unsigned aadn, unsigned in_off, unsigned out_off)
{
    unsigned char key[32], nonce[12], aad[256];
    struct gbuf pt, ref_ct, ct, ref_pt, got, inplace;
    int r_ref, r;
    unsigned bad = 0;
    cp_random(key, 32);
    cp_random(nonce, 12);
    cp_random(aad, aadn);
    gb_alloc(&pt, n, in_off);
    gb_alloc(&ref_ct, n + 16, 0);
    gb_alloc(&ct, n + 16, out_off);
    gb_alloc(&ref_pt, n, 0);
    gb_alloc(&got, n + 16, out_off);
    gb_alloc(&inplace, n + 16, in_off);
    cp_random(pt.p, n);
    use_impl(im);
    /* seal */
    r_ref = ref_seal(key, nonce, aadn ? aad : 0, aadn, pt.p, n, ref_ct.p);
    r = im->seal(key, nonce, aadn ? aad : 0, aadn, pt.p, n, ct.p);
    bad |= (r != r_ref) || memcmp(ct.p, ref_ct.p, n + 16) || !gb_guards(&ct, n + 16);
    /* seal in place (Mbed TLS allows it; no caller does it today) */
    memcpy(inplace.p, pt.p, n);
    r = im->seal(key, nonce, aadn ? aad : 0, aadn, inplace.p, n, inplace.p);
    bad |= (r != r_ref) || memcmp(inplace.p, ref_ct.p, n + 16) || !gb_guards(&inplace, n + 16);
    /* open, out of place */
    r = im->open(key, nonce, aadn ? aad : 0, aadn, ref_ct.p, n + 16, got.p);
    bad |= (r != 0) || memcmp(got.p, pt.p, n) || !gb_guards(&got, n);
    /* open in place */
    memcpy(inplace.p, ref_ct.p, n + 16);
    r = im->open(key, nonce, aadn ? aad : 0, aadn, inplace.p, n + 16, inplace.p);
    bad |= (r != 0) || memcmp(inplace.p, pt.p, n) || memcmp(inplace.p + n, ref_ct.p + n, 16) ||
           !gb_guards(&inplace, n + 16);
    /* a wrong tag / ciphertext / additional data / key: -1, output zeroed (as the reference leaves it) */
    {
        unsigned t, flipped = 0;
        for (t = 0; t < 4; ++t) {
            unsigned char k2[32];
            memcpy(inplace.p, ref_ct.p, n + 16);
            memcpy(k2, key, 32);
            if (t == 0)
                inplace.p[n + rnd() % 16] ^= (unsigned char)(1u << (rnd() % 8));
            else if (t == 1 && n)
                inplace.p[rnd() % n] ^= (unsigned char)(1u << (rnd() % 8));
            else if (t == 2 && aadn)
                aad[flipped = rnd() % aadn] ^= 1;
            else
                k2[rnd() % 32] ^= 0x80;
            memset(got.p, 0x3c, n);
            memset(ref_pt.p, 0x3c, n);
            r_ref = ref_open(k2, nonce, aadn ? aad : 0, aadn, inplace.p, n + 16, ref_pt.p);
            r = im->open(k2, nonce, aadn ? aad : 0, aadn, inplace.p, n + 16, got.p);
            bad |= (r != r_ref) || r != -1 || memcmp(got.p, ref_pt.p, n) || !gb_guards(&got, n);
            /* the same in place: the ciphertext zeroed, the tag left */
            {
                struct gbuf a;
                gb_alloc(&a, n + 16, in_off);
                memcpy(a.p, inplace.p, n + 16);
                r = im->open(k2, nonce, aadn ? aad : 0, aadn, a.p, n + 16, a.p);
                for (r_ref = 0; r_ref < (int)n; ++r_ref)
                    bad |= a.p[r_ref] != 0;
                bad |= r != -1 || memcmp(a.p + n, inplace.p + n, 16) || !gb_guards(&a, n + 16);
                gb_free(&a);
            }
            if (t == 2 && aadn)
                aad[flipped] ^= 1;   /* back */
        }
    }
    ++g_diff_cases;
    if (bad) {
        if (g_diff_bad++ < 10)
            printf("      %s: differs from the reference at n %u, aad %u, in +%u, out +%u\n", im->name, n, aadn, in_off,
                   out_off);
    }
    gb_free(&pt);
    gb_free(&ref_ct);
    gb_free(&ct);
    gb_free(&ref_pt);
    gb_free(&got);
    gb_free(&inplace);
}

static void test_diff(const struct impl* im, int quick)
{
    static const unsigned AADS[] = {0, 2, 8, 12, 128, 1, 15, 16, 17, 31, 33, 255};
    static const unsigned BIG[] = {4095, 4096, 4097, 16384 + 3, 65536, 65536 + 64 + 15, 200000 + 7, (1u << 20) + 13,
                                   8u * 1024 * 1024};
    char what[160];
    unsigned n, i;
    g_diff_cases = g_diff_bad = 0;
    for (n = 0; n <= 1100; ++n)
        diff_one(im, n, AADS[n % (sizeof(AADS) / sizeof(AADS[0]))], n % 16, (n * 7 + 3) % 16);
    for (i = 0; i < sizeof(BIG) / sizeof(BIG[0]) - (quick ? 3 : 0); ++i)
        diff_one(im, BIG[i], AADS[i % 5], i % 16, (i * 5) % 16);
    snprintf(what, sizeof(what), "%s: seal / open, both also in place / wrong tag, data, aad, key = reference (%u messages)",
             im->name, g_diff_cases);
    check(!g_diff_bad, what);
    /* fewer than 16 bytes: -1, output untouched */
    {
        unsigned char key[32] = {1}, nonce[12] = {2}, in[16] = {3};
        struct gbuf o;
        int ok = 1;
        use_impl(im);
        gb_alloc(&o, 16, 0);
        for (n = 0; n < 16; ++n)
            ok &= im->open(key, nonce, 0, 0, in, n, o.p) == -1 && gb_guards(&o, 0);
        gb_free(&o);
        snprintf(what, sizeof(what), "%s: open of 0..15 bytes: -1, output untouched", im->name);
        check(ok, what);
    }
}

#if defined(CP_SIMD)
/* ChaCha20 kernels against mbedtls_chacha20_crypt */
static void test_chacha(const char* name, chacha_fn cc)
{
    static const unsigned COUNTERS[] = {0, 1, 42, 0x7fffffff, 0xfffffffdu};
    unsigned n, c, bad = 0;
    char what[160];
    for (c = 0; c < sizeof(COUNTERS) / sizeof(COUNTERS[0]); ++c)
        for (n = 0; n <= (COUNTERS[c] > 0x80000000u ? 192u : 1100u); ++n) {
            unsigned char key[32], nonce[12];
            struct gbuf in, want, got;
            cp_random(key, 32);
            cp_random(nonce, 12);
            gb_alloc(&in, n, n % 16);
            gb_alloc(&want, n, 0);
            gb_alloc(&got, n, (n * 3) % 16);
            cp_random(in.p, n);
            mbedtls_chacha20_crypt(key, nonce, COUNTERS[c], n, in.p, want.p);
            cc(got.p, in.p, n, key, nonce, COUNTERS[c]);
            bad += memcmp(got.p, want.p, n) || !gb_guards(&got, n);
            cc(in.p, in.p, n, key, nonce, COUNTERS[c]);   /* in place */
            bad += memcmp(in.p, want.p, n) || !gb_guards(&in, n);
            gb_free(&in);
            gb_free(&want);
            gb_free(&got);
        }
    snprintf(what, sizeof(what), "%s: = mbedtls_chacha20_crypt, every length 0..1100, 5 counters, in place too", name);
    check(!bad, what);
}

#if defined(__i386__)
/* fn(arg) with the stack shift bytes past a 16-byte boundary at the call (the i386 ABI of Linux wants 0; QNX's
 * threads and callbacks do not promise it) */
static void call_shifted(void (*fn)(void*), void* arg, unsigned shift)
{
    unsigned a = shift, c = (unsigned)(size_t)fn, d = (unsigned)(size_t)arg;
    __asm__ volatile("movl %%esp, %%edi\n\t"
                     "andl $-16, %%esp\n\t"
                     "subl %%eax, %%esp\n\t"
                     "subl $12, %%esp\n\t"
                     "pushl %%edx\n\t"
                     "call *%%ecx\n\t"
                     "movl %%edi, %%esp"
                     : "+a"(a), "+c"(c), "+d"(d)
                     :
                     : "edi", "memory", "cc");
}

/* the ChaCha20 kernel, Poly1305 and cp_crypto.c's SSE2 aead_seal / aead_open (g_cp_simd 1) with the stack shifted */
static void shifted_work(void* arg)
{
    int* ok = (int*)arg;
    unsigned char key[32], nonce[12], aad[8], in[300], want[300 + 16], got[300 + 16], mac[16], mac_ref[16];
    cp_random(key, 32);
    cp_random(nonce, 12);
    cp_random(aad, sizeof(aad));
    cp_random(in, sizeof(in));
    mbedtls_chacha20_crypt(key, nonce, 1, sizeof(in), in, want);
    cp_chacha20_sse2(got, in, sizeof(in), key, nonce, 1);
    *ok &= !memcmp(got, want, sizeof(in));
    mbedtls_poly1305_mac(key, in, sizeof(in), mac_ref);
    cp_poly1305_sse2_mac(key, in, sizeof(in), mac);
    *ok &= !memcmp(mac, mac_ref, 16);
    ref_seal(key, nonce, aad, sizeof(aad), in, sizeof(in), want);
    *ok &= aead_seal(key, nonce, aad, sizeof(aad), in, sizeof(in), got) == 0 && !memcmp(got, want, sizeof(want));
    *ok &= aead_open(key, nonce, aad, sizeof(aad), want, sizeof(want), got) == 0 && !memcmp(got, in, sizeof(in));
}

static void test_shifted_stack(void)
{
    unsigned s;
    int ok = 1;
    g_cp_simd = 1;
    for (s = 0; s < 16; s += 4)
        call_shifted(shifted_work, &ok, s);
    check(ok, "cp_chacha20_sse2, cp_poly1305_sse2_mac, aead_seal / aead_open (SSE2): called with the stack 0, 4, 8, 12 "
              "bytes past 16 (32-bit x86)");
}
#endif
#endif

#if defined(CP_SIMD)
/* for the figures: the SSE2 AEAD as cp_crypto.c's, but block 0 (the Poly1305 key) on its own and the text from block 1
 * on (what cp_crypto.c's head[] saves: one ChaCha20 pass in a message of up to 64 bytes) */
static int otk_alone_open(const unsigned char key[32], const unsigned char nonce[12], const unsigned char* aad,
                          unsigned aadn, const unsigned char* in, unsigned n, unsigned char* out)
{
    unsigned char otk[32], tag[16];
    unsigned m;
    int bad;
    if (n < 16)
        return -1;
    m = n - 16;
    memset(otk, 0, sizeof(otk));
    cp_chacha20_sse2(otk, otk, 32, key, nonce, 0);
    cp_poly1305_sse2_aead(otk, aad, aadn, in, m, tag);
    bad = mbedtls_ct_memcmp(tag, in + m, 16);
    mbedtls_platform_zeroize(otk, sizeof(otk));
    mbedtls_platform_zeroize(tag, sizeof(tag));
    if (bad) {
        if (m)
            memset(out, 0, m);
        return -1;
    }
    cp_chacha20_sse2(out, in, m, key, nonce, 1);
    return 0;
}

static int otk_alone_seal(const unsigned char key[32], const unsigned char nonce[12], const unsigned char* aad,
                          unsigned aadn, const unsigned char* in, unsigned n, unsigned char* out)
{
    unsigned char otk[32];
    memset(otk, 0, sizeof(otk));
    cp_chacha20_sse2(otk, otk, 32, key, nonce, 0);
    cp_chacha20_sse2(out, in, n, key, nonce, 1);
    cp_poly1305_sse2_aead(otk, aad, aadn, out, n, out + n);
    mbedtls_platform_zeroize(otk, sizeof(otk));
    return 0;
}
#endif

static void poly_sse2(unsigned char mac[16], const unsigned char key[32], const unsigned char* m, unsigned n)
{
    cp_poly1305_sse2_mac(key, m, n, mac);
}

static void poly_scalar(unsigned char mac[16], const unsigned char key[32], const unsigned char* m, unsigned n)
{
    cp_poly1305_scalar_mac(key, m, n, mac);
}

/* a Poly1305 against Mbed TLS's: every length 0..2100 at every alignment, random and worst-case (all ones) keys and
 * messages (the carries), r at its clamped maximum */
static void test_poly_diff(const char* name, poly_fn poly)
{
    unsigned n, kind, bad = 0, cases = 0;
    char what[160];
    for (kind = 0; kind < 3; ++kind)
        for (n = 0; n <= 2100; ++n) {
            unsigned char key[32], want[16], got[16];
            struct gbuf m;
            gb_alloc(&m, n, n % 16);
            if (kind == 0) {
                cp_random(key, 32);
                cp_random(m.p, n);
            } else {
                memset(key, 0xff, 32);   /* r clamped to its largest, s all ones */
                memset(m.p, kind == 1 ? 0xff : 0x00, n);
                if (kind == 2)
                    cp_random(key + 16, 16);
            }
            mbedtls_poly1305_mac(key, m.p, n, want);
            memset(got, 0x5a, 16);
            poly(got, key, m.p, n);
            bad += memcmp(got, want, 16) != 0 || !gb_guards(&m, n);
            ++cases;
            gb_free(&m);
        }
    snprintf(what, sizeof(what), "%s: = mbedtls_poly1305_mac (%u messages: lengths 0..2100, all alignments, "
             "random / all-ones / zero)", name, cases);
    check(!bad, what);
}

/* ---- figures ---- */

static double now_s(void)
{
#if defined(_WIN32)
    LARGE_INTEGER f, c;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart / (double)f.QuadPart;
#else
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
#endif
}

/* best seconds per call of open (way 0: n bytes of plaintext and the tag in) or seal (way 1: n bytes in), aadn bytes of
 * additional data */
static double time_aead(aead_fn fn, int way, unsigned n, unsigned aadn)
{
    static unsigned char key[32] = {7}, nonce[12] = {9}, aad[128] = {1};
    unsigned char *ct = (unsigned char*)malloc(n + 16), *out = (unsigned char*)malloc(n + 16);
    double best = 1e9;
    unsigned iters = 2000000u / (n + 256) + 1, rep, k;
    memset(ct, 0x42, n);
    ref_seal(key, nonce, aad, aadn, ct, n, ct);
    for (rep = 0; rep < 7; ++rep) {
        const double t0 = now_s();
        double t;
        for (k = 0; k < iters; ++k)
            if (fn(key, nonce, aad, aadn, ct, way ? n : n + 16, out))
                printf("      (open failed in the timing)\n");
        t = (now_s() - t0) / iters;
        if (t < best)
            best = t;
    }
    free(ct);
    free(out);
    return best;
}

static double time_chacha(chacha_fn cc, unsigned n)
{
    static unsigned char key[32] = {7}, nonce[12] = {9};
    unsigned char* b = (unsigned char*)malloc(n);
    double best = 1e9;
    unsigned iters = 4000000u / (n + 64) + 1, rep, k;
    memset(b, 0x42, n);
    for (rep = 0; rep < 5; ++rep) {
        const double t0 = now_s();
        double t;
        for (k = 0; k < iters; ++k)
            cc(b, b, n, key, nonce, 1);
        t = (now_s() - t0) / iters;
        if (t < best)
            best = t;
    }
    free(b);
    return best;
}

static double time_poly(poly_fn poly, unsigned n)
{
    static unsigned char key[32] = {7};
    unsigned char* b = (unsigned char*)malloc(n);
    unsigned char mac[16];
    double best = 1e9;
    unsigned iters = 4000000u / (n + 64) + 1, rep, k;
    memset(b, 0x42, n);
    for (rep = 0; rep < 5; ++rep) {
        const double t0 = now_s();
        double t;
        for (k = 0; k < iters; ++k)
            poly(mac, key, b, n);
        t = (now_s() - t0) / iters;
        if (t < best)
            best = t;
    }
    free(b);
    return best;
}

/* one second of a 15 Mbit/s screen stream, as cp_screen.c opens and converts it: ms per second of video */
#define SCREEN_FRAMES 60
static unsigned g_frame_n[SCREEN_FRAMES];
static unsigned char* g_frame_ct[SCREEN_FRAMES];

static void screen_make(void)
{
    static const unsigned char key[32] = {7}, head[128] = {1};
    unsigned f;
    g_rng = 0x2545f4914f6cdd1dull;   /* the same frames on every host, whatever the checks drew before */
    for (f = 0; f < SCREEN_FRAMES; ++f) {
        unsigned n = f == 0 ? 200000 : 18000 + rnd() % 27000, at = 0;
        unsigned char nonce[12], *pt = (unsigned char*)malloc(n);
        while (at < n) {   /* NAL units with 4-byte lengths, as the iPhone sends */
            unsigned len = n - at - 4 < 6000 ? n - at - 4 : 1000 + rnd() % 5000;
            if (n - at < 5)
                break;
            pt[at] = (unsigned char)(len >> 24);
            pt[at + 1] = (unsigned char)(len >> 16);
            pt[at + 2] = (unsigned char)(len >> 8);
            pt[at + 3] = (unsigned char)len;
            cp_random(pt + at + 4, len);
            pt[at + 4] = (unsigned char)(f == 0 ? 0x65 : 0x41);
            at += 4 + len;
        }
        n = at;
        g_frame_n[f] = n + 16;
        g_frame_ct[f] = (unsigned char*)malloc(n + 16 + 65536);
        nonce_counter(nonce, f);
        ref_seal(key, nonce, head, sizeof(head), pt, n, g_frame_ct[f]);
        free(pt);
    }
}

static double screen_second(aead_fn open, int with_annexb)
{
    static const unsigned char key[32] = {7}, head[128] = {1};
    static unsigned char plain[300000], out[600000];
    double best = 1e9;
    unsigned rep, f, total = 0;
    for (rep = 0; rep < 5; ++rep) {
        const double t0 = now_s();
        double t;
        for (f = 0; f < SCREEN_FRAMES; ++f) {
            unsigned char nonce[12];
            int key_frame;
            nonce_counter(nonce, f);
            if (open(key, nonce, head, sizeof(head), g_frame_ct[f], g_frame_n[f], plain))
                printf("      (frame %u not authentic in the timing)\n", f);
            if (with_annexb == 1)   /* into a buffer of its own (cp_screen.c before 2026-12-18, and nal_len < 4) */
                total += annexb_convert(plain, g_frame_n[f] - 16, 4, out, sizeof(out), &key_frame);
            else if (with_annexb == 2)   /* in place (cp_screen.c with the iPhone's 4-byte NAL lengths) */
                total += annexb_convert(plain, g_frame_n[f] - 16, 4, plain, g_frame_n[f] - 16, &key_frame);
        }
        t = now_s() - t0;
        if (t < best)
            best = t;
    }
    (void)total;
    return best * 1000.0;
}

static void figures(void)
{
    static const unsigned SIZES[] = {64, 1408, 32768, 200000};   /* control, wired sound, screen, a key frame */
    unsigned i, s, bytes = 0, way;
    for (way = 0; way < 2; ++way) {
        printf("\n%s, MB/s (host), bytes + additional data ", way ? "seal" : "open");
        for (s = 0; s < sizeof(SIZES) / sizeof(SIZES[0]); ++s)
            printf("%8u+%-3u", SIZES[s], SIZES[s] == 1408 ? 8 : 128);
        printf("\n");
        for (i = 0; i < g_nimpls; ++i) {
            use_impl(&g_impls[i]);
            printf("  %-41s", g_impls[i].name);
            for (s = 0; s < sizeof(SIZES) / sizeof(SIZES[0]); ++s)
                printf("%12.1f", SIZES[s] / time_aead(way ? g_impls[i].seal : g_impls[i].open, way, SIZES[s],
                                                      SIZES[s] == 1408 ? 8 : 128) / 1e6);
            printf("\n");
        }
    }
    printf("\nChaCha20 alone, 32 KB, MB/s: mbedtls %.1f", 32768 / time_chacha(chacha_mbed, 32768) / 1e6);
#if defined(CP_SIMD)
    g_cp_simd = -1;
    if (cp_simd_sse2())
        printf(", cp_chacha20_sse2 %.1f", 32768 / time_chacha(cp_chacha20_sse2, 32768) / 1e6);
#endif
    printf("\nPoly1305 alone, 32 KB, MB/s: mbedtls %.1f", 32768 / time_poly(poly_mbed, 32768) / 1e6);
    printf(", cp scalar %.1f", 32768 / time_poly(poly_scalar, 32768) / 1e6);
    if (cp_simd_sse2())
        printf(", cp sse2 %.1f", 32768 / time_poly(poly_sse2, 32768) / 1e6);
    printf("\n");
    screen_make();
    for (i = 0; i < SCREEN_FRAMES; ++i)
        bytes += g_frame_n[i];
    printf("\none second of screen (60 frames, %.2f Mbit/s), ms per second of video (host):\n", bytes * 8.0 / 1e6);
    for (i = 0; i < g_nimpls; ++i) {
        use_impl(&g_impls[i]);
        printf("  %-41s open %7.3f   + Annex B copied %7.3f   + Annex B in place %7.3f\n", g_impls[i].name,
               screen_second(g_impls[i].open, 0), screen_second(g_impls[i].open, 1), screen_second(g_impls[i].open, 2));
    }
    printf("\nwired sound, 136 packets of 1408 bytes (one second at 48 kHz stereo), ms (host):\n");
    for (i = 0; i < g_nimpls; ++i) {
        use_impl(&g_impls[i]);
        printf("  %-41s %7.3f\n", g_impls[i].name, time_aead(g_impls[i].open, 0, 1408, 8) * 136 * 1000.0);
    }
    for (i = 0; i < SCREEN_FRAMES; ++i)
        free(g_frame_ct[i]);
}

int main(int argc, char** argv)
{
    const int quick = argc > 1 && !strcmp(argv[1], "quick"), bench = argc > 1 && !strcmp(argv[1], "bench");
    const int simd = cp_simd_sse2();
    unsigned i;
    printf("test_aead_host: %s, %d-bit, SSE2 kernels %s\n",
#if defined(__clang__)
           "clang " __clang_version__,
#elif defined(__GNUC__)
           "gcc " __VERSION__,
#else
           "?",
#endif
           (int)(8 * sizeof(void*)), simd ? "available" : "not available (Mbed TLS only)");
    add_impl("cp_crypto aead_*, g_cp_simd 0 (Mbed TLS)", aead_open, aead_seal, 0);
#if defined(CP_SIMD)
    if (simd) {
        add_impl("cp_crypto aead_*, g_cp_simd 1 (SSE2)", aead_open, aead_seal, 1);
        add_impl("SSE2, block 0 alone (no head[])", otk_alone_open, otk_alone_seal, 1);
    }
#endif
    add_impl("reference (Mbed TLS, ref_open / ref_seal)", ref_open, ref_seal, 0);
    if (!bench) {
        check(mbedtls_chacha20_self_test(0) == 0 && mbedtls_poly1305_self_test(0) == 0 &&
                  mbedtls_chachapoly_self_test(0) == 0,
              "Mbed TLS self tests (ChaCha20, Poly1305, ChaCha20-Poly1305: RFC 8439 vectors): the reference is right");
        test_poly_a3("mbedtls_poly1305_mac", poly_mbed);
        test_poly_a3("cp_poly1305_scalar_mac", poly_scalar);
        test_poly_diff("cp_poly1305_scalar_mac", poly_scalar);
        if (simd) {
            test_poly_a3("cp_poly1305_sse2_mac", poly_sse2);
            test_poly_diff("cp_poly1305_sse2_mac", poly_sse2);
        }
        test_rfc_aead();
#if defined(CP_SIMD)
        if (simd) {
            test_chacha("cp_chacha20_sse2", cp_chacha20_sse2);
#if defined(__i386__)
            test_shifted_stack();
#endif
        }
#endif
        for (i = 0; i < g_nimpls; ++i)
            test_diff(&g_impls[i], quick);
        printf("%d checks, %d failed\n", g_checks, g_failed);
    }
    if (!quick)
        figures();
    if (!bench)
        printf(g_failed ? "FAILED\n" : "ALL OK\n");
    return g_failed ? 1 : 0;
}
