/* Host test for cp_annexb.h: the conversion gives what it gave before for every well-formed frame, and stays inside
 * both buffers for the two malformed ones it used to run past.
 * SPDX-License-Identifier: GPL-3.0-only
 *   gcc -Wall -Wextra -o test_annexb_host test_annexb_host.c && ./test_annexb_host
 */
#include <stdio.h>
#include <stdlib.h>
#include "cp_annexb.h"

static int g_bad;
static void check(int ok, const char* what)
{
    if (!ok)
        ++g_bad;
    printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
}

/* the conversion as cp_screen.c had it until 2026-12-08, for well-formed input only (it is what the new one must
 * equal there) */
static unsigned old_annexb(const unsigned char* in, unsigned n, unsigned nal_len, unsigned char* out, int* key)
{
    unsigned at = 0, o = 0;
    *key = 0;
    while (at + nal_len <= n) {
        unsigned len = 0, i;
        for (i = 0; i < nal_len; ++i)
            len = len << 8 | in[at + i];
        at += nal_len;
        if (!len || at + len > n)
            break;
        if ((in[at] & 0x1f) == 5)
            *key = 1;
        memcpy(out + o, "\0\0\0\1", 4);
        memcpy(out + o + 4, in + at, len);
        o += 4 + len;
        at += len;
    }
    return o;
}

static unsigned g_seed = 12345;
static unsigned rnd(void)
{
    g_seed = g_seed * 1103515245u + 12345u;
    return g_seed >> 8;
}

/* a frame of NAL units of sensible sizes, sometimes cut short or with an empty unit at its end */
static unsigned make_frame(unsigned char* b, unsigned cap, unsigned nal_len)
{
    unsigned n = 0, units = 1 + rnd() % 6, u, i;
    for (u = 0; u < units; ++u) {
        unsigned max = nal_len == 1 ? 255 : 3000, len = 1 + rnd() % max;
        if (n + nal_len + len > cap)
            break;
        for (i = 0; i < nal_len; ++i)
            b[n++] = (unsigned char)(len >> (8 * (nal_len - 1 - i)));
        for (i = 0; i < len; ++i)
            b[n++] = (unsigned char)rnd();
    }
    switch (rnd() % 8) {
    case 0:   /* cut inside the last unit */
        n -= n ? 1 + rnd() % (n < 5 ? n : 5) : 0;
        break;
    case 1:   /* a unit of length 0 after them */
        for (i = 0; i < nal_len && n < cap; ++i)
            b[n++] = 0;
        break;
    default:
        break;
    }
    return n;
}

int main(void)
{
    static unsigned char in[32768], a[65536 + 64], b[65536 + 64];
    unsigned round, nal_len, same = 0, total = 0;
    int ka, kb;

    /* 1. well-formed and slightly damaged frames, all four length sizes: byte for byte the old result */
    for (round = 0; round < 20000; ++round) {
        nal_len = 1 + round % 4;
        {
            const unsigned n = make_frame(in, sizeof(in), nal_len);
            /* twice the frame is what cp_screen.c gives (more, in fact); enough for these frames with any length size
             * except many 1-byte units, which make_frame does not build here (its units are 128 bytes on average) */
            const unsigned oa = old_annexb(in, n, nal_len, a, &ka);
            const unsigned ob = annexb_convert(in, n, nal_len, b, 65536, &kb);
            ++total;
            if (oa == ob && ka == kb && !memcmp(a, b, oa))
                ++same;
        }
    }
    printf("      %u of %u frames converted exactly as before\n", same, total);
    check(same == total, "well-formed, cut and zero-ended frames: the same bytes and the same key frame flag as before");

    /* 2. one known frame by hand */
    {
        static const unsigned char f[] = {0, 0, 0, 2, 0x65, 0xaa, 0, 0, 0, 1, 0x41};
        static const unsigned char want[] = {0, 0, 0, 1, 0x65, 0xaa, 0, 0, 0, 1, 0x41};
        const unsigned o = annexb_convert(f, sizeof(f), 4, b, 64, &kb);
        check(o == sizeof(want) && !memcmp(b, want, o) && kb == 1, "two units with 4-byte lengths, the first a key frame slice");
    }

    /* 3. a length close to 2^32: position + length wrapped around and passed the old test */
    {
        static const unsigned char f[] = {0, 0, 0, 1, 0x41, 0xff, 0xff, 0xff, 0xf7, 1, 2, 3};
        unsigned at = 9, len = 0xfffffff7u;
        const unsigned o = annexb_convert(f, sizeof(f), 4, b, 64, &kb);
        check(at + len <= sizeof(f), "(the old test \"at + len > n\" does not catch this length: 9 + 0xfffffff7 wraps to 0)");
        check(o == 5 && kb == 0, "a NAL length of 0xfffffff7 ends the conversion: the unit before it is kept, nothing is copied");
    }

    /* 4. 1-byte lengths, units of one byte: 2 bytes in, 5 out; the output buffer of twice the frame is not enough */
    {
        const unsigned n = 20000, cap = 2 * n;
        unsigned char* f = (unsigned char*)malloc(n);
        unsigned char* out = (unsigned char*)malloc(cap + 16);
        unsigned i, o;
        for (i = 0; i < n; i += 2) {
            f[i] = 1;
            f[i + 1] = 0x41;
        }
        memset(out + cap, 0x5a, 16);
        o = annexb_convert(f, n, 1, out, cap, &kb);
        for (i = 0; i < 16 && out[cap + i] == 0x5a; ++i) {
        }
        check(n / 2 * 5 > cap, "(10000 units of one byte need 50000 bytes, the buffer has 40000)");
        check(o <= cap && o == cap / 5 * 5 && i == 16, "the conversion stops at the buffer's end: 8000 whole units, nothing written after it");
        free(f);
        free(out);
    }

    /* 5. odd arguments */
    check(annexb_convert(in, 0, 4, b, 64, &kb) == 0 && kb == 0, "an empty frame gives nothing");
    check(annexb_convert(in, 3, 4, b, 64, &kb) == 0, "a frame shorter than one length gives nothing");
    check(annexb_convert(in, 100, 0, b, 64, &kb) == 0, "a length size of 0 gives nothing (and does not loop)");
    {
        static const unsigned char f[] = {0, 0, 0, 2, 0x65, 0xaa};
        check(annexb_convert(f, sizeof(f), 4, b, 5, &kb) == 0 && kb == 0, "a unit that does not fit the output is not started");
        check(annexb_convert(f, sizeof(f), 4, b, 6, &kb) == 6 && kb == 1, "one that just fits is written");
    }

    /* 6. in-place conversion (nal_len == 4, out == in): byte-for-byte identical to out-of-place across all cases */
    {
        unsigned ip_same = 0, ip_total = 0;
        for (round = 0; round < 10000; ++round) {
            const unsigned n = make_frame(in, sizeof(in), 4);
            const unsigned oa = old_annexb(in, n, 4, a, &ka);
            unsigned ob;
            memcpy(b, in, n);
            memset(b + n, 0x5a, 16);
            ob = annexb_convert(b, n, 4, b, n, &kb);
            ++ip_total;
            if (oa == ob && ka == kb && !memcmp(a, b, oa)) {
                unsigned g;
                for (g = 0; g < 16 && b[n + g] == 0x5a; ++g) {
                }
                if (g == 16)
                    ++ip_same;
            }
        }
        printf("      %u of %u 4-byte-length frames converted identically in place\n", ip_same, ip_total);
        check(ip_same == ip_total, "in-place (nal_len == 4): well-formed, cut and zero-ended frames match out-of-place");
    }
    {
        /* in-place 2^32 wraparound unit, tight cap, and short/empty frames */
        unsigned char f1[] = {0, 0, 0, 1, 0x41, 0xff, 0xff, 0xff, 0xf7, 1, 2, 3};
        unsigned char f2[] = {0, 0, 0, 2, 0x65, 0xaa, 0, 0, 0, 1, 0x41};
        static const unsigned char want2[] = {0, 0, 0, 1, 0x65, 0xaa, 0, 0, 0, 1, 0x41};
        unsigned char f3[] = {0, 0, 0, 2, 0x65, 0xaa};
        check(annexb_convert(f1, sizeof(f1), 4, f1, sizeof(f1), &kb) == 5 && kb == 0 &&
              !memcmp(f1, "\0\0\0\1\x41", 5),
              "in-place: 0xfffffff7 length stops cleanly after keeping valid prefix");
        check(annexb_convert(f2, sizeof(f2), 4, f2, sizeof(f2), &kb) == sizeof(want2) && kb == 1 &&
              !memcmp(f2, want2, sizeof(want2)),
              "in-place: two units with key frame slice");
        check(annexb_convert(f3, sizeof(f3), 4, f3, 5, &kb) == 0 && kb == 0 && f3[3] == 2,
              "in-place: unit exceeding cap leaves buffer untouched");
        check(annexb_convert(f3, 0, 4, f3, 0, &kb) == 0 && kb == 0, "in-place: empty frame gives nothing");
        check(annexb_convert(f3, 3, 4, f3, 3, &kb) == 0 && kb == 0, "in-place: frame shorter than 4 bytes gives nothing");
    }

    printf(g_bad ? "%d FAILED\n" : "ALL OK\n", g_bad);
    return g_bad ? 1 : 0;
}
