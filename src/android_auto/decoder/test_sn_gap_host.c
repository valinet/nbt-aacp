/* Host test of nbt_screen_nav.h's sn_gap_ms(): how often the speed sign reader takes a picture.
 * SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu
 *
 *   gcc -std=gnu99 -Wall -Wextra -Wno-unused-function -Isrc/android_auto/decoder \
 *       src/android_auto/decoder/test_sn_gap_host.c -lm -o test_gap && ./test_gap
 */
#include <stdio.h>
#include "nbt_screen_nav.h"
#define SN_SIGN_KEY_MS_TEST 2000   /* nbt_sn_readback.h's SN_SIGN_KEY_MS */

static int g_bad, g_n;
static void check(const char* what, int ok) { ++g_n; if (!ok) { ++g_bad; printf("FAIL %s\n", what); } }

int main(void)
{
    /* key frames (one each 2 s while Waze guides, for the speed sign alone) */
    check("to confirm a sign, a key frame asked for", sn_gap_ms(1, 1, 0, 0) == 0);
    check("to confirm, not asked for", sn_gap_ms(1, 0, 0, 0) == 1500);
    check("each key frame (one each 2 s)", sn_gap_ms(0, 0, 0, 0) == 1500 && sn_gap_ms(0, 1, 0, 0) == 1500 &&
                                                sn_gap_ms(0, 0, 0, 0) < SN_SIGN_KEY_MS_TEST);
    /* readback */
    check("readback: to confirm (no key frame to ask for)", sn_gap_ms(1, 0, 1, 0) == 150);
    check("readback: else every 500 ms", sn_gap_ms(0, 0, 1, 0) == 500 && sn_gap_ms(0, 1, 1, 0) == 500);
    /* Android Auto's picture is 1280 x 720 (CarPlay's 480 rows): a read copies half as much again, so half as often */
    check("Android Auto, readback: every second", sn_gap_ms(0, 0, 1, 1) == 1000);
    check("Android Auto, readback: to confirm", sn_gap_ms(1, 0, 1, 1) == 150);
    check("Android Auto, key frames as CarPlay", sn_gap_ms(0, 0, 0, 1) == 1500);
    printf("%d checks, %d failed\n", g_n, g_bad);
    return g_bad != 0;
}
