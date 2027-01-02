/* Shared parser for WIFI_AP_FILE (/fs/ram3/nbt-wifi-ap) and WIFI_AP_KEPT (wifi.ap).
 * SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu
 *
 * Lines written by nbt_wifi: "ssid <S>", "passphrase <P>", "channel <N>", "bssid <hh:hh:hh:hh:hh:hh>".
 * Used by both wired CarPlay (nbt_carplay.c) and wired Android Auto (nbt_native_service.c), and channel helper
 * by nbt_wifi.c. Plain C, static inline, no dynamic allocation.
 */
#ifndef NBT_WIFI_AP_FILE_H
#define NBT_WIFI_AP_FILE_H

#include <ctype.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "wifi_link.h"

struct wifi_ap_info {
    char ssid[33];
    char passphrase[64];
    char bssid[18];
    unsigned channel;
};

static inline unsigned wifi_ap_channel(const char* text)
{
    const char* p = text;
    while (p && *p) {
        if (!strncmp(p, "channel ", 8)) {
            unsigned ch = 0;
            return sscanf(p + 8, "%u", &ch) == 1 ? ch : 0;
        }
        p = strchr(p, '\n');
        if (p)
            ++p;
    }
    return 0;
}

static inline int wifi_ap_parse(const char* text, struct wifi_ap_info* out)
{
    const char* p = text;
    char line[128];
    unsigned i;
    if (!text || !out)
        return -1;
    memset(out, 0, sizeof(*out));
    while (*p) {
        const char* e = strchr(p, '\n');
        const size_t k = e ? (size_t)(e - p) : strlen(p);
        if (k < sizeof(line)) {
            size_t len = k;
            memcpy(line, p, k);
            while (len && (line[len - 1] == '\r' || line[len - 1] == '\n'))
                --len;
            line[len] = 0;
            if (!strncmp(line, "ssid ", 5))
                snprintf(out->ssid, sizeof(out->ssid), "%s", line + 5);
            else if (!strncmp(line, "passphrase ", 11))
                snprintf(out->passphrase, sizeof(out->passphrase), "%s", line + 11);
            else if (!strncmp(line, "channel ", 8))
                out->channel = (unsigned)atoi(line + 8);
            else if (!strncmp(line, "bssid ", 6))
                snprintf(out->bssid, sizeof(out->bssid), "%s", line + 6);
        }
        p += k + (e ? 1 : 0);
    }
    if (!out->ssid[0] || !out->passphrase[0] || !out->channel || strlen(out->bssid) != 17)
        return -1;
    for (i = 0; i < 17; ++i) {
        if (i % 3 == 2) {
            if (out->bssid[i] != ':')
                return -1;
        } else if (!isxdigit((unsigned char)out->bssid[i]))
            return -1;
    }
    return 0;
}

static inline int wifi_ap_read_one(const char* path, struct wifi_ap_info* out)
{
    char text[512];
    int fd;
    ssize_t n;
    if (!path || !out)
        return -1;
    fd = open(path, O_RDONLY);
    if (fd < 0)
        return -1;
    n = read(fd, text, sizeof(text) - 1);
    close(fd);
    if (n <= 0)
        return -1;
    text[n] = 0;
    return wifi_ap_parse(text, out);
}

static inline int wifi_ap_read(const char* primary, const char* fallback, struct wifi_ap_info* out)
{
    if (primary && wifi_ap_read_one(primary, out) == 0)
        return 0;
    if (fallback && wifi_ap_read_one(fallback, out) == 0)
        return 0;
    return -1;
}

#endif
