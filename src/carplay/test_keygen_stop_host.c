/* nbt_carplay host test: the stop-aware waits of the lockdown code (cp_lockdown.c, compiled in here)
 * SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 the NBT Android Auto contributors
 *
 * Two waits: the RSA-2048 key generation of the pairing (gen_key, the in-process fallback of nbt_keygen) and the
 * wait for a frame of the USB multiplexor (mux_frame). On the head unit the key takes 6 to 56 s and the frame wait
 * runs up to several seconds, and nothing else can end either of them.
 *
 * Needs Mbed TLS (headers and libraries). Nothing here opens a device or reads the random device: the random numbers
 * of the key are a fixed xorshift stream (host test; the key's strength is not what is tested).
 * The stop is the program's own: SIGTERM with a handler that sets g_stop, raised from inside the stage (the
 * generator's N-th request, the USB read of the frame wait) on the thread that is in it.
 *
 * Scenarios: a key made with no stop (regression); SIGTERM during the key generation: the generator is not called
 * again and gen_key fails (fix 6); SIGTERM during the frame wait: mux_frame returns at once (fix 6).
 *
 * Build and run (WSL or Linux, repository root; MBEDTLS = an Mbed TLS 3.6.7 tree of a build; 32-bit: that tree built
 * with -m32 and -m32 here; a sanitizer flag for the sanitizer runs):
 *   gcc -std=gnu99 -Wall -Wextra -O1 -g -pthread -Isrc/carplay -I$MBEDTLS/include src/carplay/test_keygen_stop_host.c \
 *       -o test_keygen_stop -L$MBEDTLS/library -lmbedtls -lmbedx509 -lmbedcrypto
 *   ./test_keygen_stop     (exit 0 = every check passed)
 * Builds against the unpatched cp_lockdown.c and the patched one alike; the two stop scenarios fail on the unpatched
 * one.
 */
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "cp.h"
#include "cp_lockdown.c"   /* the unit under test: gen_key and mux_frame are static there */

volatile int g_stop;
struct cp_options g_opt;

static long long now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static int g_term_set;
static long long g_term_ms;

static void raise_term(void)
{
    g_term_set = 1;
    g_term_ms = now_ms();
    raise(SIGTERM);   /* the program's handler sets g_stop on this thread, before raise returns */
}

static void on_term(int s)
{
    (void)s;
    g_stop = 1;
}

void say(const char* fmt, ...)
{
    (void)fmt;
}

long long ms_now(void)
{
    return now_ms();
}

void sleep_ms(unsigned ms)
{
    usleep(ms * 1000);
}

void cp_step(int rank, const char* fmt, ...)
{
    (void)rank;
    (void)fmt;
}

void put16(unsigned char* p, unsigned v)
{
    p[0] = (unsigned char)(v >> 8);
    p[1] = (unsigned char)v;
}

void put32(unsigned char* p, unsigned v)
{
    put16(p, v >> 16);
    put16(p + 2, v & 0xffff);
}

unsigned get16(const unsigned char* p)
{
    return ((unsigned)p[0] << 8) | p[1];
}

unsigned get32(const unsigned char* p)
{
    return (get16(p) << 16) | get16(p + 2);
}

void flag_clear(const char* path)
{
    (void)path;
}

void flag_set(const char* path, const char* text)
{
    (void)path;
    (void)text;
}

int state_read(const char* name, void* buf, unsigned size)
{
    (void)name;
    (void)buf;
    (void)size;
    return -1;
}

int state_write(const char* name, const void* data, unsigned n)
{
    (void)name;
    (void)data;
    (void)n;
    return -1;
}

/* ---- random numbers: a fixed xorshift stream (no device) ---- */

static unsigned long long g_rng = 0x2545f4914f6cdd1dull;
static unsigned g_rng_calls, g_raise_at_call;   /* raise SIGTERM at this generator request (0: never) */
static unsigned g_calls_after_term;             /* generator requests that reached cp_rng after the SIGTERM */

void cp_random(void* out, size_t n)
{
    unsigned char* b = (unsigned char*)out;
    size_t i;
    for (i = 0; i < n; ++i) {
        g_rng ^= g_rng << 13;
        g_rng ^= g_rng >> 7;
        g_rng ^= g_rng << 17;
        b[i] = (unsigned char)(g_rng >> 29);
    }
}

/* the generator of the pairing (cp_rng, Mbed TLS f_rng): what mbedtls_rsa_gen_key draws from */
int cp_rng(void* ctx, unsigned char* out, size_t n)
{
    (void)ctx;
    if (g_term_set)
        ++g_calls_after_term;
    cp_random(out, n);
    if (++g_rng_calls == g_raise_at_call) {
        g_raise_at_call = 0;
        raise_term();
    }
    return 0;
}

/* ---- the multiplexor: usb_xfer answers "nothing came" (ETIMEDOUT) after 10 ms, as a read that brings nothing does
 * ---- */

static unsigned g_xfer_calls, g_xfer_raise_at;   /* raise SIGTERM at this read (0: never) */
static unsigned g_xfer_after_term;
static struct usb g_dummy_usb;

int usb_gone(void)
{
    return 0;
}

int usb_xfer(struct usb_pipe* p, void* data, unsigned n, unsigned ms, unsigned* actual)
{
    (void)p;
    (void)data;
    (void)n;
    (void)ms;
    *actual = 0;
    if (g_term_set)
        ++g_xfer_after_term;
    if (++g_xfer_calls == g_xfer_raise_at) {
        g_xfer_raise_at = 0;
        raise_term();
    }
    usleep(10000);
    return ETIMEDOUT;
}

static int g_pass, g_fail;

#define CHECK(c)                                                                             \
    do {                                                                                     \
        if (c)                                                                               \
            ++g_pass;                                                                        \
        else {                                                                               \
            ++g_fail;                                                                        \
            fprintf(stderr, "  FAIL line %d: %s\n", __LINE__, #c);                           \
        }                                                                                    \
    } while (0)

static int g_scen_ok, g_scen_bad;

/* a scenario passed when it added no failed check */
static void scenario_done(int fails_before)
{
    if (g_fail == fails_before)
        ++g_scen_ok;
    else
        ++g_scen_bad;
}

int main(void)
{
    static char pem[4096];
    mbedtls_pk_context k;
    long long t;
    int rc, f0;
    alarm(300);
    setvbuf(stdout, 0, _IOLBF, 0);
    signal(SIGTERM, on_term);

    /* regression: no stop, the key is made (RSA-2048) */
    f0 = g_fail;
    mbedtls_pk_init(&k);
    t = now_ms();
    rc = gen_key(&k, pem, sizeof(pem));
    t = now_ms() - t;
    printf("  key with no stop: rc %d after %lld ms\n", rc, t);
    CHECK(rc == 0);
    CHECK(mbedtls_pk_get_bitlen(&k) == 2048);
    CHECK(strstr(pem, "BEGIN") != 0);
    mbedtls_pk_free(&k);
    CHECK(g_stop == 0);
    scenario_done(f0);

    /* fix 6: SIGTERM at the 3rd random number request of the key generation; the generator must not be asked again */
    f0 = g_fail;
    mbedtls_pk_init(&k);
    g_raise_at_call = g_rng_calls + 3;
    rc = gen_key(&k, pem, sizeof(pem));
    t = now_ms() - g_term_ms;   /* from the SIGTERM to the return of gen_key */
    printf("  SIGTERM in the key generation: rc %d, %lld ms from the SIGTERM to the return, %u requests after it\n", rc,
           t, g_calls_after_term);
    CHECK(g_term_set);
    CHECK(rc != 0);
    CHECK(g_calls_after_term == 0);   /* the baseline makes the whole key: about a thousand more requests */
    CHECK(t < 1000);
    mbedtls_pk_free(&k);
    scenario_done(f0);

    /* fix 6: SIGTERM at the first read of the multiplexor's frame wait (3 s budget): mux_frame gives up at once */
    f0 = g_fail;
    g_term_set = 0;
    g_xfer_after_term = 0;
    g_xfer_calls = 0;
    g_xfer_raise_at = 1;
    g_mux.u = &g_dummy_usb;
    {
        unsigned char f[256];
        unsigned n = 0;
        rc = mux_frame(f, &n, 3000);
    }
    t = now_ms() - g_term_ms;   /* from the SIGTERM to the return of mux_frame */
    printf("  SIGTERM in the frame wait: rc %d, %lld ms from the SIGTERM to the return, %u reads after it\n", rc, t,
           g_xfer_after_term);
    CHECK(rc == -1);
    CHECK(t < 500);   /* the baseline waits out the 3 s budget */
    CHECK(g_xfer_after_term == 0);
    scenario_done(f0);

    printf("keygen_stop: %d scenarios, %d passed, %d failed; checks: %d passed, %d failed\n", g_scen_ok + g_scen_bad,
           g_scen_ok, g_scen_bad, g_pass, g_fail);
    return g_scen_bad ? 1 : 0;
}
