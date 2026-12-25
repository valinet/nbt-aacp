/* nbt_wifi: pure recovery decisions for beacon queue / USB wedge handling (tested by test_wifi_host.c).
 * SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu
 * (license and the section 7 permission for the head unit's libraries: NOTICE.md, "GPLv3 parts")
 */
#ifndef NBT_WIFI_HEALTH_H
#define NBT_WIFI_HEALTH_H

#define WIFI_BEACON_FAIL_MAX 5u   /* consecutive failed push_beacon() calls (25 chip retries) -> reset */

struct wifi_health {
    unsigned beacon_fails;
    int beacon_wedged;
    int usb_wedged;
    int unplugged;
};

/* Record one push_beacon() outcome (ok != 0 on success). Returns 1 once WIFI_BEACON_FAIL_MAX failures happen in a row. */
static inline int wifi_health_beacon(struct wifi_health* h, int ok)
{
    if (ok) {
        h->beacon_fails = 0;
        return 0;
    }
    ++h->beacon_fails;
    if (h->beacon_fails >= WIFI_BEACON_FAIL_MAX) {
        h->beacon_wedged = 1;
        return 1;
    }
    return 0;
}

/* The RTL8188EU started again in place (nbt_wifi.c, chip_again()): at most one start in AGAIN_MS; the fourth in AGAIN_ROW_MS
 * does not help any more: 0, and give_up is set (the process ends, as for a wedged beacon queue). */
#define WIFI_AGAIN_MS 10000
#define WIFI_AGAIN_ROW_MS 120000
struct wifi_again {
    long long at[4];   /* the last starts, the newest first; 0: none */
    unsigned n;
    int give_up;
};

static inline int wifi_again_now(struct wifi_again* a, long long now)
{
    if (a->n && now - a->at[0] < WIFI_AGAIN_MS)
        return 0;
    if (a->n >= 3 && now - a->at[2] < WIFI_AGAIN_ROW_MS) {
        a->give_up = 1;
        return 0;
    }
    a->at[3] = a->at[2];
    a->at[2] = a->at[1];
    a->at[1] = a->at[0];
    a->at[0] = now;
    ++a->n;
    return 1;
}

/* After one stick run ends: exit the nbt_wifi process so QNX io-usb releases every handle/URB and native_service
 * spawns a fresh process whenever the stick was unplugged, a bulk-out abort wedged, the beacon queue wedged, or
 * wusb_close() left transfers with the stack. */
static inline int wifi_health_need_exit(const struct wifi_health* h, int close_left)
{
    return h->unplugged || h->usb_wedged || h->beacon_wedged || close_left > 0;
}

#endif
