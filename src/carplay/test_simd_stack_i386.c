/* nbt_carplay host test: the SSE2 AEAD kernels (cp_chacha20_sse2.h, cp_poly1305_sse2.h) on a real 32-bit x86 CPU,
 * called with the stack 0, 4, 8 and 12 bytes past a 16-byte boundary. SPDX-License-Identifier: GPL-3.0-only
 *
 * QNX 6.5 does not promise a 16-byte stack to a thread or a callback; the kernels keep vectors on theirs with movdqa,
 * which faults on a misaligned address, so they align it themselves (force_align_arg_pointer, cp_simd.h). Rosetta and
 * Wine on an Apple CPU do not fault there (test_aead_host.c's shifted-stack check passes either way): this one runs on
 * an x86 CPU. Freestanding (its own _start, Linux's int $0x80 for write and exit, its own memcpy / memset / memcmp),
 * so a 64-bit Linux without 32-bit libraries builds it (WSL included):
 *
 *   python3 scripts/aead_host_test.py --stack-i386          (builds, runs, and runs the control below)
 * or by hand, with a string.h of the three declarations in shim/:
 *   gcc -m32 -O2 -march=i686 -std=gnu99 -Wall -Wextra -ffreestanding -nostdlib -static -fno-pic -no-pie \
 *       -fno-stack-protector -fno-tree-loop-distribute-patterns -Ishim -Isrc/carplay \
 *       src/carplay/test_simd_stack_i386.c -o test_simd_stack_i386 && ./test_simd_stack_i386
 * (gcc 4.4, QNX 6.5's: without -no-pie and -fno-tree-loop-distribute-patterns, both newer; checked with Debian's
 * gcc 4.4.5 i386 on 2026-12-18)
 *
 * Exit 0 = every check passed. The control: the same with -DCP_SIMD_ALIGN_STACK= (the kernels without their own stack
 * alignment) must die of SIGSEGV on the first shifted call; if it does not, the CPU does not fault and the run says
 * nothing (the script checks both).
 * Checks, at each of the four stack offsets: RFC 8439 2.8.2 (the AEAD vector) sealed as cp_crypto.c's aead_seal does
 * it; cp_chacha20_sse2 against a plain C ChaCha20 at every length 0..300 and counters 0, 1, 0xfffffffe;
 * cp_poly1305_sse2_aead and cp_poly1305_sse2_mac against the header's scalar Poly1305 at every length 0..300. */
#include <stddef.h>
#include <string.h>
#include "cp_chacha20_sse2.h"
#include "cp_poly1305_sse2.h"

#if !defined(__i386__) || !defined(CP_SIMD)
#error "32-bit x86 only (gcc -m32)"
#endif

void* memcpy(void* d, const void* s, size_t n)
{
    unsigned char* a = (unsigned char*)d;
    const unsigned char* b = (const unsigned char*)s;
    while (n--)
        *a++ = *b++;
    return d;
}

void* memset(void* d, int c, size_t n)
{
    unsigned char* a = (unsigned char*)d;
    while (n--)
        *a++ = (unsigned char)c;
    return d;
}

int memcmp(const void* x, const void* y, size_t n)
{
    const unsigned char *a = (const unsigned char*)x, *b = (const unsigned char*)y;
    for (; n; --n, ++a, ++b)
        if (*a != *b)
            return *a - *b;
    return 0;
}

static void say(const char* s)
{
    unsigned n = 0;
    int r;
    while (s[n])
        ++n;
    __asm__ volatile("int $0x80" : "=a"(r) : "a"(4), "b"(1), "c"(s), "d"(n) : "memory");   /* write(1, s, n) */
    (void)r;
}

static unsigned g_seed = 12345;

static unsigned char rnd(void)
{
    g_seed = g_seed * 1103515245u + 12345u;
    return (unsigned char)(g_seed >> 16);
}

static void fill(unsigned char* p, unsigned n)
{
    while (n--)
        *p++ = rnd();
}

static unsigned hex(unsigned char* out, const char* h)
{
    unsigned n = 0;
    for (; h[0] && h[1]; h += 2) {
        unsigned v = 0, i;
        for (i = 0; i < 2; ++i)
            v = v * 16 + (unsigned)(h[i] <= '9' ? h[i] - '0' : h[i] - 'a' + 10);
        out[n++] = (unsigned char)v;
    }
    return n;
}

/* ChaCha20 in plain C (RFC 8439 2.3, 2.4) */
#define ROTL(x, n) (((x) << (n)) | ((x) >> (32 - (n))))
#define QR(a, b, c, d)  \
    a += b;             \
    d ^= a;             \
    d = ROTL(d, 16);    \
    c += d;             \
    b ^= c;             \
    b = ROTL(b, 12);    \
    a += b;             \
    d ^= a;             \
    d = ROTL(d, 8);     \
    c += d;             \
    b ^= c;             \
    b = ROTL(b, 7);

static void chacha_ref(unsigned char* o, const unsigned char* in, unsigned n, const unsigned char* key,
                       const unsigned char* nonce, unsigned counter)
{
    while (n) {
        unsigned s[16], x[16], i;
        unsigned char ks[64];
        s[0] = 0x61707865;
        s[1] = 0x3320646e;
        s[2] = 0x79622d32;
        s[3] = 0x6b206574;
        memcpy(s + 4, key, 32);
        s[12] = counter++;
        memcpy(s + 13, nonce, 12);
        memcpy(x, s, 64);
        for (i = 0; i < 10; ++i) {
            QR(x[0], x[4], x[8], x[12]) QR(x[1], x[5], x[9], x[13]) QR(x[2], x[6], x[10], x[14])
            QR(x[3], x[7], x[11], x[15]) QR(x[0], x[5], x[10], x[15]) QR(x[1], x[6], x[11], x[12])
            QR(x[2], x[7], x[8], x[13]) QR(x[3], x[4], x[9], x[14])
        }
        for (i = 0; i < 16; ++i)
            x[i] += s[i];
        memcpy(ks, x, 64);
        for (i = 0; i < 64 && n; ++i, --n)
            *o++ = *in++ ^ ks[i];
    }
}

/* RFC 8439 2.8.2, sealed as cp_crypto.c's aead_seal_sse2 does: blocks 0 and 1 in one pass (head), the rest from 2 */
static int rfc_aead(void)
{
    static const char* const text = "Ladies and Gentlemen of the class of '99: If I could offer you only one tip for "
                                    "the future, sunscreen would be it.";
    unsigned char key[32], nonce[12], aad[12], want[114 + 16], got[114 + 16], head[128];
    hex(key, "808182838485868788898a8b8c8d8e8f909192939495969798999a9b9c9d9e9f");
    hex(nonce, "070000004041424344454647");
    hex(aad, "50515253c0c1c2c3c4c5c6c7");
    hex(want, "d31a8d34648e60db7b86afbc53ef7ec2a4aded51296e08fea9e2b5a736ee62d63dbea45e8ca9671282fafb69da92728b"
              "1a71de0a9e060b2905d6a5b67ecd3b3692ddbd7f2d778b8c9803aee328091b58fab324e4fad675945585808b4831d7bc"
              "3ff4def08e4b7a9de576d26586cec64b61161ae10b594f09e26a7e902ecbd0600691");
    memset(head, 0, 64);
    memcpy(head + 64, text, 64);
    cp_chacha20_sse2(head, head, 128, key, nonce, 0);
    cp_chacha20_sse2(got + 64, (const unsigned char*)text + 64, 114 - 64, key, nonce, 2);
    memcpy(got, head + 64, 64);
    cp_poly1305_sse2_aead(head, aad, sizeof(aad), got, 114, got + 114);
    return !memcmp(got, want, sizeof(want));
}

static int chacha_all(void)
{
    static const unsigned COUNTERS[] = {0, 1, 0xfffffffeu};
    unsigned char key[32], nonce[12], in[300], want[300], got[300];
    unsigned c, n;
    int ok = 1;
    for (c = 0; c < 3; ++c)
        for (n = 0; n <= sizeof(in); ++n) {
            fill(key, 32);
            fill(nonce, 12);
            fill(in, n);
            chacha_ref(want, in, n, key, nonce, COUNTERS[c]);
            cp_chacha20_sse2(got, in, n, key, nonce, COUNTERS[c]);
            ok &= !memcmp(got, want, n);
            cp_chacha20_sse2(in, in, n, key, nonce, COUNTERS[c]);   /* in place */
            ok &= !memcmp(in, want, n);
        }
    return ok;
}

static int poly_all(void)
{
    static const unsigned AADS[] = {0, 8, 128};
    unsigned char key[32], aad[128], msg[300], want[16], got[16];
    unsigned a, n;
    int ok = 1;
    for (a = 0; a < 3; ++a)
        for (n = 0; n <= sizeof(msg); ++n) {
            fill(key, 32);
            fill(aad, AADS[a]);
            fill(msg, n);
            cp_poly1305_scalar_aead(key, aad, AADS[a], msg, n, want);
            cp_poly1305_sse2_aead(key, aad, AADS[a], msg, n, got);
            ok &= !memcmp(got, want, 16);
            cp_poly1305_scalar_mac(key, msg, n, want);
            cp_poly1305_sse2_mac(key, msg, n, got);
            ok &= !memcmp(got, want, 16);
        }
    return ok;
}

struct job {
    int (*fn)(void);
    int ok;
};

static void run_job(void* arg)
{
    struct job* j = (struct job*)arg;
    j->ok = j->fn();
}

/* fn(arg) with the stack shift bytes past a 16-byte boundary at the call */
static void call_shifted(void (*fn)(void*), void* arg, unsigned shift)
{
    unsigned a = shift, c = (unsigned)fn, d = (unsigned)arg;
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

int test_main(void)
{
    static const struct {
        const char* name;
        int (*fn)(void);
    } T[] = {
        {"RFC 8439 2.8.2 sealed with the kernels          ", rfc_aead},
        {"cp_chacha20_sse2 = C, 0..300 bytes, 3 counters  ", chacha_all},
        {"cp_poly1305_sse2_aead / _mac = scalar, 0..300   ", poly_all},
    };
    unsigned t, s;
    int bad = 0;
    if (!cp_simd_sse2()) {
        say("test_simd_stack_i386: this CPU has no SSE2\n");
        return 1;
    }
    for (t = 0; t < sizeof(T) / sizeof(T[0]); ++t)
        for (s = 0; s < 16; s += 4) {
            struct job j;
            char line[] = "  stack +NN  ";
            j.fn = T[t].fn;
            j.ok = 0;
            line[9] = (char)('0' + s / 10);
            line[10] = (char)('0' + s % 10);
            say(line);
            say(T[t].name);
            call_shifted(run_job, &j, s);
            say(j.ok ? "ok\n" : "WRONG\n");
            bad |= !j.ok;
        }
    say(bad ? "FAILED\n" : "ALL OK (32-bit x86, a real CPU)\n");
    return bad;
}

__asm__(".globl _start\n"
        "_start:\n\t"
        "andl $-16, %esp\n\t"
        "call test_main\n\t"
        "movl %eax, %ebx\n\t"
        "movl $1, %eax\n\t"   /* exit */
        "int $0x80\n");
