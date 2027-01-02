/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu. GNU GPL version 3 with the additional permission in NOTICE.md (GPLv3 parts). */
/* day_night.h - the car's day or night as the Android Auto session tells the phone (aa_video_capture.cpp car_night,
 * Android Auto's night mode), as one rule for every reader of the two files: nbt_decoder.c takes it for the colours of
 * Android Auto's volume look. Pure: the readers read the files themselves, NBT_DAY_NIGHT_TEXT bytes at most (the
 * text a NUL-terminated string of the first NBT_DAY_NIGHT_TEXT - 1 bytes), and pass the text, or 0 for no file, an
 * unreadable or an empty one. C and C++03.
 *
 *   NBT_DAY_NIGHT_SCHEME (Display > "Suggested Appearance"): "night..." night, "day..." day, anything else or none: Automatic
 *   NBT_DAY_NIGHT_HEADLIGHTS (the HMI plugin's nightPoll): '{"headlights":N}', 0 day, any other N night. What Automatic
 *   goes by, already decided (nbt_day_night_by_car): the car's own day / night signal, the headlights while it is not
 *   known. It stays at night when the ignition takes the lights with it (nbt_day_night_waits)
 *   NBT_DAY_NIGHT_SIGNAL (nbt_knob): the car's own signal as it comes, "1" day, "2" night; no file before the first one.
 *   The plugin reads it, and nbt_cluster, which draws again when it changes
 */
#ifndef NBT_DAY_NIGHT_H
#define NBT_DAY_NIGHT_H

#include <stdlib.h>
#include <string.h>

#define NBT_DAY_NIGHT_SCHEME "/var/opt/hmi/data/rw/NbtAndroidAutoRT/color-scheme"
#define NBT_DAY_NIGHT_HEADLIGHTS "/fs/ram3/nbt-aa-night"
#define NBT_DAY_NIGHT_SIGNAL "/fs/ram3/nbt-aa-daynight-car"
enum { NBT_DAY_NIGHT_TEXT = 96 };

/* 1 night, 0 day, -1 unknown (Automatic without the headlights' value, or a value that is no number). The scheme
 * decides when it says one of the two, so with headlights 0 the answer is the scheme's alone (-1: the headlights
 * decide, a reader need not open their file before) */
static inline int nbt_day_night(const char* scheme, const char* headlights)
{
    const char* p;
    if (scheme && !strncmp(scheme, "night", 5))
        return 1;
    if (scheme && !strncmp(scheme, "day", 3))
        return 0;
    if (!headlights)
        return -1;
    p = strstr(headlights, "\"headlights\":");
    if (!p)
        return -1;
    p += 13;
    if (*p < '0' || *p > '9')
        return -1;
    return atoi(p) != 0 ? 1 : 0;
}

/* NBT_DAY_NIGHT_SIGNAL's text: 1 night, 0 day, -1 no valid value */
static inline int nbt_day_night_signal(const char* text)
{
    if (!text || (text[0] != '1' && text[0] != '2') || (text[1] && text[1] != '\n'))
        return -1;
    return text[0] == '2' ? 1 : 0;
}

/* Automatic: the car's own signal; while it is not known the headlights. Each -1 not known, 0 day / off, above 0 night / on;
 * so is the answer (the headlights' number as it is) */
static inline int nbt_day_night_by_car(int signal, int headlights)
{
    return signal >= 0 ? signal : headlights;
}

/* day after night has to stand for 2 s with the ignition on (why: the plugin's nightPoll), all else counts at once. told:
 * what the phones have, now: what the car says, whichever of its values that is from; ms and key_ms: how long ago the last
 * of them and the ignition's last change came. 1: not yet */
static inline int nbt_day_night_waits(int told, int now, int ignition, long long ms, long long key_ms)
{
    return told > 0 && !now && (!ignition || ms < 2000 || key_ms < 2000);
}

#endif
