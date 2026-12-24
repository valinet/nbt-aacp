// cluster_arrival.hpp - the arrival time and the distance to the destination in the cluster's on-board computer
// (cluster-arrival, Navigation "Arrival time and distance in the cluster"; off by default).
//
// One Status of NavStd, 52/00 fkt D10 op C, 9 bytes, to the cluster (0101), as iDrive's navigation sends it while it
// guides; the cluster then fills the on-board computer's arrival time and distance and places its range mark beside
// the fuel gauge by the same distance (seen on one F10 with a 6WB cluster):
//   [distance u32 BE][unit][hour][minute][00][02]      unit 2 metric: metres, 3 / 4 imperial (GB / US): 1/1000 mile;
//                                                     rounded to 100 below 10 000, else to 1 000 (half up)
//   [ff ff ff ff][unit][fd][fd][00][00]                no route: the row's dashes, the mark off
// The arrival = the cluster's own clock (its Status of E0 fkt 515: [3] hour, [4] minute, [5] second; without [5] the
// second counts as 0) + the phone's seconds to the destination, both aged to now, and the seconds of the sum dropped
// (floored, not rounded); never the head unit's clock. The phone's values: Android Auto's 0x8007 field 2, the first
// destination, as the session reads it: eta_sec in nav.state (always there), and with the flag file the metres and
// the monotonic ms of the message that gave eta_sec (dest_m, dest_at).
// Pacing (step): a route form when its bytes change, at most one message per kGapMs (iDrive's navigation repeats its
// own every 2 s), the same one once more after the car's network was away (State::again, set where nbt_cluster draws
// everything again), the no-route form once when the guidance ends; nothing while iDrive's navigation draws (it owns the
// row then) and nothing with the option off. Every message passes gate() first; a refusal stops it until a restart.
// A JayJay3071/nbt-android-auto sender of the same message showed the way.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace carrival {

enum {
    kLen = 9, kFBlock = 0x52, kFkt = 0xD10, kOp = 0xC,
    kMaxDist = 20000000,         // the largest distance sent (20 000 km in metres; 12 427 miles in 1/1000 mile)
    kGapMs = 2000,               // between two messages
    kDestMaxAgeMs = 120000,      // the phone's last destination values count this long (a phone can go quiet for
                                 // a while as it guides; the seconds are aged meanwhile)
    kClockMaxAgeMs = 120000,     // a clock reading counts this long (carried on by the monotonic clock)
    kMaxEtaS = 7 * 86400         // the phone's seconds count below a week (a negative int32 comes as -1 or less)
};

// ---- the message ------------------------------------------------------------------------------------------------------
// the unit byte from the phone's display unit (nav.state's unit: 1 m, 2 / 3 km, 4 / 5 mi, 6 ft, 7 yd): metric 2, yards
// (GB) 3, feet (US) 4; miles alone keep the imperial unit seen before, else 4; none yet (0) keeps the one before, else 2
inline int unitFor(int phoneUnit, int before) {
    if (phoneUnit >= 1 && phoneUnit <= 3) return 2;
    if (phoneUnit == 6) return 4;
    if (phoneUnit == 7) return 3;
    if (phoneUnit == 4 || phoneUnit == 5) return before == 3 || before == 4 ? before : 4;
    return before >= 2 && before <= 4 ? before : 2;
}
// the distance field: metres, or 1/1000 mile for units 3 / 4; to 100 below 10 000, else to 1 000, half up
inline uint32_t distance(long long metres, int unit) {
    unsigned long long v = metres < 0 ? 0 : (unsigned long long)metres;
    if (unit != 2) v = (v * 621371ULL + 500000ULL) / 1000000ULL;   // 1 m = 0.621371 / 1000 mile
    v = v < 10000 ? (v + 50) / 100 * 100 : (v + 500) / 1000 * 1000;
    return (uint32_t)v;
}
// the arrival's minute of the day: the clock h:m:s read clockAgeMs ago, plus the phone's seconds reported etaAgeMs ago
// (no less than 0), the seconds of the sum dropped (floored), past midnight from 0 again
inline int minuteOfDay(int h, int m, int s, long long clockAgeMs, long long etaS, long long etaAgeMs) {
    long long left = etaS * 1000 - (etaAgeMs > 0 ? etaAgeMs : 0);
    if (left < 0) left = 0;
    const long long ms = (h * 3600LL + m * 60 + s) * 1000 + (clockAgeMs > 0 ? clockAgeMs : 0) + left;
    return (int)(ms / 60000 % 1440);
}
inline void noRoute(int unit, uint8_t out[kLen]) {
    static const uint8_t k[kLen] = { 0xff, 0xff, 0xff, 0xff, 2, 0xfd, 0xfd, 0, 0 };
    memcpy(out, k, kLen);
    out[4] = (uint8_t)unit;
}
inline bool route(long long metres, int unit, int minute, uint8_t out[kLen]) {
    if (metres < 0 || metres > kMaxDist || unit < 2 || unit > 4 || minute < 0 || minute >= 1440) return false;
    const uint32_t d = distance(metres, unit);
    out[0] = (uint8_t)(d >> 24); out[1] = (uint8_t)(d >> 16); out[2] = (uint8_t)(d >> 8); out[3] = (uint8_t)d;
    out[4] = (uint8_t)unit;
    out[5] = (uint8_t)(minute / 60);
    out[6] = (uint8_t)(minute % 60);
    out[7] = 0;      // 24 h (1 / 2 would be the 12 h suffixes)
    out[8] = 0x02;   // as iDrive's navigation sends it under a day to go
    return true;
}
// the MOST message (nbt::most::Msg): transmission 0 / TXControl 0, src 0 and tag FFFF (the client puts in ours)
template <class M> void fill(M& m, uint16_t cluster, const uint8_t pay[kLen]) {
    m.txType = 0; m.varTag = 1; m.varVal = 0;
    m.dst = cluster; m.src = 0; m.fblock = kFBlock; m.inst = 0; m.fkt = kFkt; m.opType = kOp; m.hdrTag = 0xFFFFu;
    m.data.assign(pay, pay + kLen);
}
// the check before every send: 0 = it may go, else the field that is wrong (nothing is sent then)
template <class M> const char* gate(const M& m, uint16_t cluster) {
    if (!cluster || m.dst != cluster) return "dst";
    if (m.src != 0) return "src";
    if (m.fblock != kFBlock || m.inst != 0) return "FBlock / instance";
    if (m.fkt != kFkt) return "function";
    if (m.opType != kOp) return "op";
    if (m.txType != 0 || m.varTag != 1 || m.varVal != 0) return "transmission";
    if (m.hdrTag != 0xFFFFu) return "header tag";
    if (m.data.size() != (size_t)kLen) return "length";
    const uint8_t* d = &m.data[0];
    if (d[4] < 2 || d[4] > 4) return "unit";
    const uint32_t dist = ((uint32_t)d[0] << 24) | ((uint32_t)d[1] << 16) | ((uint32_t)d[2] << 8) | d[3];
    if (dist == 0xFFFFFFFFu) return d[5] != 0xfd || d[6] != 0xfd || d[7] || d[8] ? "no-route form" : 0;
    if (dist > (uint32_t)kMaxDist) return "distance";
    if (d[5] > 23) return "hour";
    if (d[6] > 59) return "minute";
    if (d[7]) return "am/pm";
    if (d[8] != 0 && d[8] != 2) return "day";
    return 0;
}

// ---- when ---------------------------------------------------------------------------------------------------------------
struct Input {
    bool on;                          // the option's flag file is there
    bool bmw;                         // iDrive's navigation draws (nbt_cluster yields to it)
    bool guiding;                     // the phone's guidance would be shown (nbt_cluster's want)
    long long destM, etaS, destAgeMs; // the phone's values and their age (-1: none)
    int unit;                         // unitFor()
    bool clock;                       // a reading of the cluster's clock exists
    int h, m, s;
    long long clockAgeMs;
};
struct State {
    bool shown, off;                  // ours is in the row; off: refused by gate(), nothing more until a restart
    bool again;                       // the car's network was away: the next route goes out also when it is unchanged
    uint8_t last[kLen];
    long long lastMs;                 // the last message's time (-1: none yet)
    State() : shown(false), off(false), again(false), lastMs(-1) { memset(last, 0, sizeof(last)); }
};
enum Act { kNothing, kRoute, kClear };
// what goes out at t; kRoute / kClear with out filled. Nothing is built while the option is off and nothing is shown.
inline Act step(const Input& in, State& st, long long t, uint8_t out[kLen]) {
    if (st.off) return kNothing;
    if (in.bmw) { st.shown = false; return kNothing; }   // iDrive's navigation fills the row: never cleared by us
    const bool gap = st.lastMs < 0 || t - st.lastMs >= kGapMs;
    const bool dest = in.on && in.guiding && in.destM >= 0 && in.destM <= kMaxDist && in.etaS >= 0 &&
                      in.etaS < kMaxEtaS && in.destAgeMs >= 0 && in.destAgeMs <= kDestMaxAgeMs;
    if (!dest) {
        if (!st.shown || !gap) return kNothing;
        noRoute(st.last[4], out);
        return kClear;
    }
    if (!in.clock || in.clockAgeMs < 0 || in.clockAgeMs > kClockMaxAgeMs) return kNothing;   // the row keeps its values
    if (!route(in.destM, in.unit, minuteOfDay(in.h, in.m, in.s, in.clockAgeMs, in.etaS, in.destAgeMs), out))
        return kNothing;
    if (!gap || (st.shown && !st.again && !memcmp(out, st.last, kLen))) return kNothing;
    return kRoute;
}
// after a message went out
inline void sent(State& st, Act a, const uint8_t out[kLen], long long t) {
    if (a == kNothing) return;
    memcpy(st.last, out, kLen);
    st.lastMs = t;
    st.shown = a == kRoute;
    st.again = false;
}
// at the end of nbt_cluster: the no-route form if ours is shown (and iDrive's navigation is not drawing)
inline bool clearAtEnd(const State& st, bool bmw, uint8_t out[kLen]) {
    if (st.off || !st.shown || bmw) return false;
    noRoute(st.last[4], out);
    return true;
}

}  // namespace carrival
