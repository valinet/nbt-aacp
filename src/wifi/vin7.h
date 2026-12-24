/* vin7.h: the last 7 characters of the car's VIN and the detected car make ("BMW", or "MINI" on MINI NBT /
 * /mnt/data/iba.mini / car-make), for the access point's name ("BMW " or "MINI " and the last 5 of the VIN,
 * docs/WIRELESS-LOCAL-WIFI.md).
 * The HMI plugin gets the VIN from iDrive's car data (CDS vehicle.VIN) and leaves only these 7 in VIN7_FILE; nbt_wifi keeps
 * them in VIN7_KEPT, so from the second start on the name is known at once. Host test: test_wifi_host.c.
 * SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu
 * (license and the section 7 permission for the head unit's libraries: NOTICE.md, "GPLv3 parts")
 */
#ifndef NBT_VIN7_H
#define NBT_VIN7_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define VIN7_FILE "/fs/ram3/nbt-aa-vin7"                                  /* the plugin, RAM */
#define VIN7_KEPT "/var/opt/hmi/data/rw/NbtAndroidAutoRT/wifi.vin7"       /* nbt_wifi, written only when it changes */

#ifndef CAR_MAKE_FILE
#define CAR_MAKE_FILE "/var/opt/hmi/data/rw/NbtAndroidAutoRT/car-make"
#endif
#ifndef MINI_IBA_PATH
#define MINI_IBA_PATH "/mnt/data/iba.mini"
#endif
#ifndef MINI_SCREEN_FILE
#define MINI_SCREEN_FILE "/var/opt/hmi/data/rw/NbtAndroidAutoRT/mini-screen"
#endif
#ifndef MINI_SCREEN_OFF_FILE
#define MINI_SCREEN_OFF_FILE "/var/opt/hmi/data/rw/NbtAndroidAutoRT/mini-screen.off"
#endif
#ifndef SPLIT800_FILE
#define SPLIT800_FILE "/var/opt/hmi/data/rw/NbtAndroidAutoRT/split800"
#endif

/* case-insensitive exact match for "mini" (portable across C89/C99/C++98) */
static inline int car_make_is_mini(const char* make)
{
    static const char k_mini[] = "mini";
    size_t i;
    if (!make || !*make)
        return 0;
    for (i = 0; k_mini[i]; ++i) {
        const char c = (make[i] >= 'A' && make[i] <= 'Z') ? (char)(make[i] - 'A' + 'a') : make[i];
        if (c != k_mini[i])
            return 0;
    }
    return make[i] == 0;
}

/* car make: CAR_MAKE_FILE override, else NBT_CAR_MAKE env, else "MINI" when MINI_IBA_PATH exists, else "BMW" */
static inline void car_make_get(char* out, size_t size)
{
    FILE* f;
    const char* env;
    if (!size)
        return;
    out[0] = 0;
    f = fopen(CAR_MAKE_FILE, "r");
    if (f) {
        if (fgets(out, (int)size, f)) {
            size_t n = strlen(out), a = 0;
            while (n && (out[n - 1] == '\n' || out[n - 1] == '\r' || out[n - 1] == ' ' || out[n - 1] == '\t'))
                out[--n] = 0;
            while (a < n && (out[a] == ' ' || out[a] == '\t'))
                ++a;
            if (a)
                memmove(out, out + a, n - a + 1);
        }
        fclose(f);
        if (out[0])
            return;
    }
    env = getenv("NBT_CAR_MAKE");
    if (env && env[0]) {
        snprintf(out, size, "%s", env);
        return;
    }
    snprintf(out, size, "%s", access(MINI_IBA_PATH, F_OK) == 0 ? "MINI" : "BMW");
}

static inline int car_is_mini(void)
{
    char make[24];
    car_make_get(make, sizeof(make));
    return car_make_is_mini(make);
}

/* 1 if MINI rounded-bezel insets should be active (manual mini-screen flag, or auto-detected MINI without split800 / mini-screen.off) */
static inline int car_mini_screen(void)
{
    if (access(MINI_SCREEN_FILE, F_OK) == 0)
        return 1;
    return car_is_mini() && access(SPLIT800_FILE, F_OK) != 0 && access(MINI_SCREEN_OFF_FILE, F_OK) != 0;
}

/* text: a CDS value ({"VIN":"WBA..."}), a whole VIN or its last 7 characters. The last run of exactly 17 or 7 letters and
 * digits with at least 4 digits in its last 7 (a BMW serial number; never a key's name): 1 and out, capitals; else 0 */
static inline int vin7_from(const char* text, char out[8])
{
    int found = 0;
    while (*text) {
        size_t n = 0, i;
        unsigned digits = 0;
        while ((text[n] >= '0' && text[n] <= '9') || (text[n] >= 'A' && text[n] <= 'Z') || (text[n] >= 'a' && text[n] <= 'z'))
            ++n;
        if (n == 17 || n == 7) {
            const char* p = text + n - 7;
            for (i = 0; i < 7; ++i)
                digits += p[i] >= '0' && p[i] <= '9';
            if (digits >= 4) {
                for (i = 0; i < 7; ++i)
                    out[i] = (char)(p[i] >= 'a' && p[i] <= 'z' ? p[i] - 32 : p[i]);
                out[7] = 0;
                found = 1;
            }
        }
        text += n ? n : 1;
    }
    return found;
}

/* what the car is called over Wi-Fi and in CarPlay, the same as its Bluetooth: "<make> " and the VIN's last 5
 * (user 2026-12-17; "BMW" by default, "MINI" on MINI NBT); vin7 empty or 0: "<make> NBT" */
static inline void car_name(const char* vin7, char* out, size_t size)
{
    char make[24];
    car_make_get(make, sizeof(make));
    snprintf(out, size, "%s %s", make, vin7 && strlen(vin7) == 7 ? vin7 + 2 : "NBT");
}

/* the 7 characters in one of the two files: 1, 0 */
static inline int vin7_read(const char* path, char out[8])
{
    char b[64];
    size_t n;
    FILE* f = fopen(path, "r");
    if (!f)
        return 0;
    n = fread(b, 1, sizeof(b) - 1, f);
    fclose(f);
    b[n] = 0;
    return vin7_from(b, out);
}

#endif
