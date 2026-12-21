/* nbt_carplay host test: acp_sign (cp_acp.c, compiled in here) gives up when the program is asked to end.
 * SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 the NBT Android Auto contributors
 *
 * It does not poll the chip for up to 5 s then: in its first signature (sign_once) and in a repeated one (the
 * signature did not fit the certificate and the chip signs again). The chip's I2C node is an in-memory register file
 * behind open / read / write / close, so the test never opens a device. The signature check is a stub (cp_crypto.c
 * is not linked).
 *
 * The stop is the program's own: SIGTERM with a handler that sets g_stop (as nbt_carplay.c's `stopped`), raised from
 * the chip's own status read on the thread that is in acp_sign ("SIGTERM in the stage"), so no timing is involved.
 * Scenarios: a healthy signature and the retry of one that does not fit (regression, the signature check is
 * untouched), SIGTERM during the first signing and during a repeated one (fix 6), a call made after the program was
 * asked to end, which also shows the lock was released by the give-up (fix 6).
 *
 * Build and run (WSL or Linux, repository root; gcc 13; add -m32 for the 32-bit run, a sanitizer flag for the
 * sanitizer runs):
 *   gcc -std=gnu99 -Wall -Wextra -O1 -g -pthread -Isrc/carplay src/carplay/test_acp_stop_host.c -o test_acp_stop
 *   ./test_acp_stop        (exit 0 = every check passed)
 * Builds against the unpatched cp_acp.c and the patched one alike; on the unpatched one the two stop scenarios fail.
 */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "cp.h"

/* the chip: an in-memory register file */
static unsigned char g_reg;                  /* register selected by the last write */
static int g_started;                        /* "start" (register 0x10 = 1) was written */
static int g_polls;                          /* status reads since the start */
static int g_ready_polls;                    /* the signature is ready from this status read on (0: never) */
static int g_raise_poll;                     /* raise SIGTERM at this status read (0: never) ... */
static int g_raise_sign;                     /* ... of this signing (0: of any) */
static int g_signs;                          /* signings started */
static int g_ready_upto = 1000;              /* the chip finishes signings up to this one; later ones never */
static int g_fits_from = 1;                  /* the signature check accepts the signings from this one on */
static long long g_term_ms;                  /* when that SIGTERM was raised */
static int g_term_set;

static long long now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static int fake_open(const char* path, int flags)
{
    (void)path;
    (void)flags;
    return 5;
}

static int fake_close(int fd)
{
    (void)fd;
    return 0;
}

static ssize_t fake_write(int fd, const void* data, size_t n)
{
    const unsigned char* b = (const unsigned char*)data;
    (void)fd;
    g_reg = b[0];
    if (g_reg == 0x10 && n > 1 && b[1] == 1) {
        g_started = 1;
        g_polls = 0;
        ++g_signs;
    }
    return (ssize_t)n;
}

static ssize_t fake_read(int fd, void* out, size_t n)
{
    unsigned char* o = (unsigned char*)out;
    (void)fd;
    memset(o, 0, n);
    switch (g_reg) {
    case 0x00:
        o[0] = 0x03;   /* protocol 2.0B */
        o[2] = 2;
        break;
    case 0x30:
        o[1] = 4;      /* certificate: 4 bytes */
        break;
    case 0x10:
        if (g_started)
            ++g_polls;
        if (g_started && g_raise_poll && g_polls == g_raise_poll && (!g_raise_sign || g_signs == g_raise_sign)) {
            g_raise_poll = 0;
            g_term_set = 1;
            g_term_ms = now_ms();
            raise(SIGTERM);   /* the program's own handler sets g_stop, on this thread, before raise returns */
        }
        o[0] = g_started && g_ready_polls && g_polls >= g_ready_polls && g_signs <= g_ready_upto ? 0x10 : 0x01;
        break;
    case 0x11:
        o[1] = 8;      /* signature: 8 bytes */
        break;
    case 0x12: {   /* the signature: a different one for every signing */
        size_t i;
        for (i = 0; i < n; ++i)
            o[i] = (unsigned char)(g_signs * 16 + (int)i);
        break;
    }
    default:
        break;
    }
    return (ssize_t)n;
}

#define open fake_open
#define close fake_close
#define read fake_read
#define write fake_write
#include "cp_acp.c"   /* the unit under test */
#undef open
#undef close
#undef read
#undef write

volatile int g_stop;
struct cp_options g_opt;

void say(const char* fmt, ...)
{
    (void)fmt;
}

long long ms_now(void)
{
    return now_ms();
}

void put16(unsigned char* p, unsigned v)
{
    p[0] = (unsigned char)(v >> 8);
    p[1] = (unsigned char)v;
}

unsigned get16(const unsigned char* p)
{
    return ((unsigned)p[0] << 8) | p[1];
}

/* the signature check (cp_crypto.c): the signings from g_fits_from on fit the certificate */
int acp_signature_fits(const unsigned char* cert, unsigned certn, const unsigned char* dg, unsigned dn,
                       const unsigned char* sig, unsigned sn)
{
    (void)cert;
    (void)certn;
    (void)dg;
    (void)dn;
    (void)sig;
    (void)sn;
    return g_signs >= g_fits_from;
}

static void on_term(int s)
{
    (void)s;
    g_stop = 1;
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

/* one acp_sign with a 20-byte challenge; returns its duration in ms and its result in *rc */
static long long sign_timed(int* rc)
{
    static const unsigned char challenge[20] = {1, 2, 3};
    unsigned char sig[128];
    unsigned slen = 0;
    const long long t = now_ms();
    *rc = acp_sign(challenge, (unsigned)sizeof(challenge), sig, &slen);
    return now_ms() - t;
}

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
    const unsigned char* cert = 0;
    unsigned certn = 0;
    int rc = -1, f0, signs0;
    long long t;
    alarm(60);
    setvbuf(stdout, 0, _IOLBF, 0);
    signal(SIGTERM, on_term);
    CHECK(acp_cert(&cert, &certn) == 0);   /* the certificate is known: every signature is checked against it */

    /* regression: the chip is ready at its 5th status read; no stop */
    f0 = g_fail;
    g_ready_polls = 5;
    t = sign_timed(&rc);
    printf("  healthy chip: rc %d after %lld ms\n", rc, t);
    CHECK(rc == 0);
    CHECK(g_polls >= 5);
    CHECK(g_stop == 0);
    scenario_done(f0);

    /* regression: the first signature does not fit the certificate, the chip signs again and the second does */
    f0 = g_fail;
    signs0 = g_signs;
    g_fits_from = g_signs + 2;
    t = sign_timed(&rc);
    printf("  a signature that does not fit, then one that does: rc %d after %lld ms, %d signings\n", rc, t,
           g_signs - signs0);
    CHECK(rc == 0);
    CHECK(g_signs - signs0 == 2);
    CHECK(g_stop == 0);
    scenario_done(f0);

    /* fix 6: SIGTERM at the 3rd status read of a signing the chip never finishes; the call must end within a few polls
     * */
    f0 = g_fail;
    g_ready_polls = 0;
    g_raise_poll = 3;
    sign_timed(&rc);
    t = now_ms() - g_term_ms;   /* from the SIGTERM to the return of acp_sign */
    printf("  SIGTERM during the signing: rc %d, %lld ms from the SIGTERM to the return\n", rc, t);
    CHECK(g_term_set);
    CHECK(rc != 0);
    CHECK(t < 600);   /* the unpatched code polls on for about 5 s */
    scenario_done(f0);

    /* fix 6: the first signature does not fit, the chip signs again, and the SIGTERM comes during that second signing
     * (which the chip never finishes): acp_sign leaves at once, no third signing, and the lock is free again */
    f0 = g_fail;
    g_stop = 0;
    g_term_set = 0;
    g_ready_polls = 2;
    g_ready_upto = g_signs + 1;      /* the next signing finishes, the one after never */
    g_fits_from = 100000;            /* and nothing fits */
    g_raise_sign = g_signs + 2;
    g_raise_poll = 3;
    signs0 = g_signs;
    sign_timed(&rc);
    t = now_ms() - g_term_ms;
    printf("  SIGTERM during a repeated signing: rc %d, %lld ms from the SIGTERM to the return, %d signings\n", rc, t,
           g_signs - signs0);
    CHECK(g_term_set);
    CHECK(rc != 0);
    CHECK(t < 600);
    CHECK(g_signs - signs0 == 2);
    scenario_done(f0);

    /* fix 6: asked to end before the call; the give-up released the lock, so this call gets it at once */
    f0 = g_fail;
    t = sign_timed(&rc);
    printf("  asked to end before the call: rc %d after %lld ms\n", rc, t);
    CHECK(rc != 0);
    CHECK(t < 600);
    scenario_done(f0);

    printf("acp_stop: %d scenarios, %d passed, %d failed; checks: %d passed, %d failed\n", g_scen_ok + g_scen_bad,
           g_scen_ok, g_scen_bad, g_pass, g_fail);
    return g_scen_bad ? 1 : 0;
}
