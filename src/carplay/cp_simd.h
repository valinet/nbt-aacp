/* nbt_carplay: SSE2 for the AEAD of the screen, sound and control streams (cp_crypto.c), shared by its kernels
 * (cp_chacha20_sse2.h, cp_poly1305_sse2.h). SPDX-License-Identifier: GPL-3.0-only
 *
 * As hq_resample.h does it, so that the QNX 6.5 gcc 4.4.2 builds it with the flags it has (-O2, no -msse2): GCC's
 * vector extensions (+ ^ | & ~ only: no vector shifts, no v[i], no __builtin_shuffle, all newer than 4.4) and the
 * __builtin_ia32_* functions of SSE2, in functions of their own with the target attribute (only these have SSE code),
 * which also align their stack (QNX's may be on 4 bytes only: the vectors they keep there need 16). No *mmintrin.h:
 * gcc 4.4 refuses them without -msse2. No union or struct with a vector member either (bytes and CP_LOADU /
 * CP_STOREU instead): gcc 4.4 lays such a type out for the file, without SSE, and an SSE2 function that uses it makes
 * it crash (internal compiler error at -O1 and up; gcc 4.4.5 i386, 2026-12-18; a vector alone, or the same union
 * declared inside the function, is fine).
 * GCC (4.4 up to 16, the same text) uses the builtins below as they are; clang has them too, except the unaligned
 * load / store (CP_LOADU / CP_STOREU). Only what cp_chacha20_sse2.h uses is here (cp_poly1305_sse2.h is assembly).
 *
 * cp_simd_sse2(): 1 when the CPU has SSE2 and the OS saves the XMM registers (QNX: SIMD and FXSR in the syspage, as
 * hq_resample.h asks), and the package file aead-scalar (CP_SIMD_OFF_FILE) is absent; otherwise 0 and cp_crypto.c
 * keeps Mbed TLS, as before.
 * Asked once; two threads asking at once both store the same answer. g_cp_simd can be set by a host test. */
#ifndef NBT_CARPLAY_CP_SIMD_H
#define NBT_CARPLAY_CP_SIMD_H

#include <stddef.h>
#include <string.h>

#if !defined(CP_NO_SIMD) && defined(__GNUC__) && (defined(__i386__) || defined(__x86_64__))
#define CP_SIMD 1
#endif

#define CP_SIMD_OFF_FILE "/var/opt/hmi/data/rw/NbtAndroidAutoRT/aead-scalar"   /* Mbed TLS as before */

/* 1 the SSE2 kernels, 0 Mbed TLS, -1 not asked yet. One per file that includes this header (static): cp_crypto.c in
 * nbt_carplay, and the host tests */
static int g_cp_simd = -1;

#if defined(CP_SIMD)
#include <cpuid.h>
#if defined(__QNXNTO__)
#include <sys/syspage.h>
#include <unistd.h>
#endif

typedef int cp_v4si __attribute__((vector_size(16)));
typedef short cp_v8hi __attribute__((vector_size(16)));
typedef char cp_v16qi __attribute__((vector_size(16)));

#if !defined(CP_SIMD_ALIGN_STACK)   /* (a host test may define it empty, to see the stack check fail without) */
#if defined(__i386__)
#define CP_SIMD_ALIGN_STACK force_align_arg_pointer,
#else
#define CP_SIMD_ALIGN_STACK
#endif
#endif
/* a kernel: SSE2 code only in here; called from code without SSE (never inlined into it) */
#define CP_SSE2_FN static __attribute__((target("sse2"), CP_SIMD_ALIGN_STACK noinline, unused))

/* 16 bytes from / to any address (clang: a struct with a vector member, which only gcc 4.4 has trouble with) */
#if defined(__clang__)
struct cp_u128 {
    cp_v4si v;
} __attribute__((packed, may_alias));
#define CP_LOADU(p) (((const struct cp_u128*)(const void*)(p))->v)
#define CP_STOREU(p, x) (((struct cp_u128*)(void*)(p))->v = (x))
#else
#define CP_LOADU(p) ((cp_v4si)__builtin_ia32_loaddqu((const char*)(p)))
#define CP_STOREU(p, x) __builtin_ia32_storedqu((char*)(p), (cp_v16qi)(x))
#endif
/* the same in clang and GCC: each 32-bit lane shifted (n a constant), pshufd, 16-bit pshuflw / pshufhw */
#define CP_SLL32(v, n) __builtin_ia32_pslldi128((v), (n))
#define CP_SRL32(v, n) __builtin_ia32_psrldi128((v), (n))
#define CP_SHUF32(v, imm) __builtin_ia32_pshufd((v), (imm))
#define CP_SHUFLO16(v, imm) ((cp_v4si)__builtin_ia32_pshuflw((cp_v8hi)(v), (imm)))
#define CP_SHUFHI16(v, imm) ((cp_v4si)__builtin_ia32_pshufhw((cp_v8hi)(v), (imm)))

static int cp_simd_sse2(void) __attribute__((unused));
static int cp_simd_sse2(void)
{
    if (g_cp_simd < 0) {
        unsigned a = 0, b = 0, c = 0, d = 0;
        int ok = __get_cpuid(1, &a, &b, &c, &d) && (d & (1u << 26));   /* CPUID.1:EDX.SSE2 */
#if defined(__QNXNTO__)
        const unsigned f = SYSPAGE_ENTRY(cpuinfo)->flags;
        ok = ok && (f & X86_CPU_SIMD) && (f & X86_CPU_FXSR) && access(CP_SIMD_OFF_FILE, F_OK) != 0;
#endif
        g_cp_simd = ok;
    }
    return g_cp_simd;
}
#else
static int cp_simd_sse2(void) __attribute__((unused));
static int cp_simd_sse2(void)
{
    g_cp_simd = 0;
    return 0;
}
#endif

/* wipes n bytes the compiler cannot leave out (stack copies of keys, key streams, Poly1305 state): the C library's
 * memset through a volatile pointer, as Mbed TLS's mbedtls_platform_zeroize (a byte loop of volatile stores costs the
 * Atom a cycle or two a byte, a few hundred bytes a message) */
static void* (*const volatile cp_wipe_memset)(void*, int, size_t) __attribute__((unused)) = memset;
static void cp_wipe(void* p, unsigned n) __attribute__((unused));
static void cp_wipe(void* p, unsigned n)
{
    cp_wipe_memset(p, 0, n);
}

#endif
