/* m_car.h: whether this is a car of BMW M's (M2, M3, M4 ...), for what only they have: the M view and the Engine / EDC / Steering
 * readout in the cluster. For the plugin, its menu (settings.hpp) and nbt_cluster. Host test: test_cluster_detect_host.cpp.
 * SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu
 * (license and the section 7 permission for the head unit's libraries: NOTICE.md, "GPLv3 parts")
 */
#ifndef NBT_M_CAR_H
#define NBT_M_CAR_H

#include <stdio.h>
#include <unistd.h>

#define M_CAR_FILE "/fs/ram3/nbt-aa-m-car"                                 /* the plugin, RAM: the VIN says a car of BMW M's */
#define M_CAR_ON "/var/opt/hmi/data/rw/NbtAndroidAutoRT/m-car"             /* by hand: it is one ... */
#define M_CAR_OFF "/var/opt/hmi/data/rw/NbtAndroidAutoRT/m-car-off"        /* ... or it is none */

/* a car of BMW M's (M3, M4, M2 ...): the whole VIN begins with WBS, its maker's code, where a BMW with an M sport package has
 * WBA. 1 yes, 0 no, -1 no whole VIN in the text */
static inline int vin_m_car(const char* text)
{
    while (*text) {
        size_t n = 0;
        while ((text[n] >= '0' && text[n] <= '9') || (text[n] >= 'A' && text[n] <= 'Z') || (text[n] >= 'a' && text[n] <= 'z'))
            ++n;
        if (n == 17)
            return (text[0] == 'W' || text[0] == 'w') && (text[1] == 'B' || text[1] == 'b') && (text[2] == 'S' || text[2] == 's');
        text += n ? n : 1;
    }
    return -1;
}

/* whether this is one: by hand (the files m-car / m-car-off, for a head unit from another car), else as the plugin says by the
 * VIN. top: "" or a test's folder */
static inline int m_car(const char* top)
{
    static const char* const file[] = { M_CAR_ON, M_CAR_OFF, M_CAR_FILE };
    char path[256];
    int i;
    for (i = 0; i < 3; ++i) {
        snprintf(path, sizeof(path), "%s%s", top, file[i]);
        if (access(path, F_OK) == 0)
            return i != 1;
    }
    return 0;
}

#endif
