// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
//
// aa_car.h - the car's speed and gear for Android Auto's sensors CAR_SPEED and GEAR (aa_video_capture.cpp posts them,
// patches/nbt-aad-zz-sensor-vehicle.patch sends them).
//   speed  the wheels' on the MOST bus, heard by nbt_knob (knob/wheel_speed.hpp): /fs/ram3/nbt-aa-speed "<ms> <mm/s>",
//          negative in reverse. While that is missing or old: iDrive's driving.speedActual (km/h) from the plugin's
//          /fs/ram3/nbt-aa-trip, which comes only when it changes, so it holds for 10 s, a 0 for good.
//   gear   iDrive's driving.gear from /fs/ram3/nbt-aa-gear: 1 N, 2 R, 3 P, 5 to 14 D; 15 on a manual gearbox: not known
// Pure, host-tested (test_aa_car_host.cpp). Times are CLOCK_MONOTONIC ms.
#ifndef NBT_AA_CAR_H
#define NBT_AA_CAR_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { AA_CAR_GEAR_NONE = -1, AA_CAR_WHEEL_MS = 2000, AA_CAR_IDRIVE_MS = 10000 };

struct aa_car {
    long idrive;          // the last driving.speedActual in mm/s, -1 none yet
    long long idrive_at;  // when it last changed
};

static inline void aa_car_init(struct aa_car* c) { c->idrive = -1; c->idrive_at = 0; }

// Android Auto's gear (0 neutral, 100 drive, 101 park, 102 reverse) from '{"gear":2}', AA_CAR_GEAR_NONE when it says nothing
static inline int aa_car_gear(const char* text)
{
    const char* p = strstr(text, "\"gear\":");
    const int g = p ? atoi(p + 7) : 0;
    return g == 1 ? 0 : g == 2 ? 102 : g == 3 ? 101 : g >= 5 && g < 15 ? 100 : AA_CAR_GEAR_NONE;
}

// driving.speedActual in mm/s from the trip file's text, -1 none
static inline long aa_car_idrive_speed(const char* text)
{
    const char* p = strstr(text, "\"speedActual\":");
    char* e;
    double v;
    if (!p)
        return -1;
    v = strtod(p + 14, &e);
    return e != p + 14 && v >= 0 && v <= 400 ? (long)(v / 0.0036 + 0.5) : -1;
}

// The speed now: 1 and *mm_s, or 0 when nothing says it. wheel / trip: the two files' text ("" when not there).
static inline int aa_car_speed(struct aa_car* c, const char* wheel, const char* trip, int gear, long long now, long* mm_s)
{
    long long at = 0;
    long w = 0;
    const int heard = sscanf(wheel, "%lld %ld", &at, &w) == 2 && at <= now;
    const long v = aa_car_idrive_speed(trip);
    if (v >= 0 && v != c->idrive) {
        c->idrive = v;
        c->idrive_at = now;
    }
    if (heard && now - at <= AA_CAR_WHEEL_MS) {
        *mm_s = w;
        return 1;
    }
    if (v >= 0) {
        *mm_s = gear == 102 ? -v : v;
        return !v || now - c->idrive_at <= AA_CAR_IDRIVE_MS;
    }
    *mm_s = 0;
    return heard && !w;   // the car is quiet while it stands
}

#endif
