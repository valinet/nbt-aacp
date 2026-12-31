// near_turn.hpp - how near a turn the guidance may cover an M car's readout in the cluster (nbt_cluster, cluster-near-only,
// cluster-near-fast, cluster-near-speed and cluster-m-delay). Pure, host-tested (test_cluster_detect_host.cpp).
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Valentin Radu
#pragma once
#include <stdlib.h>
#include <string.h>

namespace nearturn {

enum { kNone = -1, kMax = 5000, kFastKmh = 97 };   // no limit; metres; 60 mph

inline int metres(int m) { return m < 0 ? 0 : m > kMax ? kMax : m; }

// cluster-near-fast: "2414" metres or "always". False: no distance in it, so it does not count
inline bool fastLine(const char* s, int& limit) {
    if (!strncmp(s, "always", 6)) { limit = kNone; return true; }
    char* e;
    const long m = strtol(s, &e, 10);
    if (e == s) return false;
    limit = metres(m > kMax ? kMax : m < 0 ? 0 : (int)m);
    return true;
}
// cluster-near-speed: the speed in km/h from which it counts, 60 mph for none or no sensible one
inline int cutoff(int kmh) { return kmh >= 20 && kmh <= 300 ? kmh : kFastKmh; }
// the speed in the plugin's /fs/ram3/nbt-aa-trip (driving.speedActual {"speedActual":88.5}, km/h); -1: none in it
inline double speedIn(const char* trip) {
    const char* p = strstr(trip, "driving.speedActual ");
    const char* q = p ? strstr(p, "\"speedActual\":") : 0;
    const char* end = p ? strchr(p, '\n') : 0;
    if (!q || (end && q > end)) return -1;
    q += 14;
    char* e;
    const double v = strtod(q, &e);
    return e != q && v >= 0 && v <= 400 ? v : -1;
}
// fast from kmh on, slow again 8 km/h (5 mph) below it; an unknown speed changes nothing
inline bool isFast(bool fast, double speed, int kmh) { return speed < 0 ? fast : speed >= (fast ? kmh - 8 : kmh); }

// Near the turn: 50 m more to leave than to enter, an unknown distance is not near. The limit may change with the speed on
// the way: once shown for a turn, the guidance stays until that turn is behind (the distance jumps up), so braking for an
// exit does not take it away again
struct Near {
    bool on; int lim; long long least;
    Near() : on(false), lim(0), least(0) {}
    void judgeAnew() { lim = 0; }   // the driver chose another distance: that one counts at once
    bool update(long long dist, int limit) {   // limit: kNone is no limit (nothing is held back then)
        if (dist < 0 || limit < 0) { on = false; return false; }
        if (!on || dist > least + 150 || limit > lim) lim = limit;
        if (!on || dist < least || dist > least + 150) least = dist;
        on = lim > 0 && dist <= (on ? lim + 50 : lim);
        return on;
    }
};

// After the driver moved the guidance from the HUD into the cluster (M1 to M2, to overtake): the M readout stays first, this
// long. Not this near a turn: the HUD shows its M view then, so the directions would be nowhere
enum { kDelayMax = 30, kDelayNear = 300 };
inline int delaySeconds(int s) { return s >= 0 && s <= kDelayMax ? s : 0; }
inline bool delayed(long long t, long long till, long long dist) { return t < till && !(dist >= 0 && dist <= kDelayNear); }

}   // namespace nearturn
