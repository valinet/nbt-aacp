// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Valentin Radu
//
// motion_feed.hpp - the car's wheel counters and yaw rate, listened to on the MOST bus, and its GPS receiver's position
// (nbt_knob asks for that one) for the phone's location (Features "Use the car's GPS in CarPlay / Android Auto" only;
// nbt_carplay's cp_location.c, loc_records; the receiver only Android Auto's aa_track.h).
// FBlock 05 instance 00, op Status, from 3002 to 200C and other receivers. Car 2026-12-15 (manual gearbox): both axles
// and the yaw rate 10 times a second, the direction only when it changes, no 22C; another car's is what the log line
// answers. Values big endian:
//   CA1 front axle (10 bytes), CA2 rear axle (6): left u16, right u16 (counters modulo 65535, FFFF invalid), a 12 bit
//       time in 10 ms steps; 626 direction (1 byte: 1 forward, 2 reverse, 7 invalid)
//   624 yaw rate (2): (raw - 32768) x 5 millidegrees a second, FFFF invalid; 22C reverse gear (1), only noted
// FBlock 52 instance 00 fkt 440, op Status, from the navigation (2030) once a second to who asked for it, 23 bytes: the GPS
// receiver before BMW's navigation moves it onto a street (an F10 with NBT_H14174A, 2026-12-31, where iDrive's service
// menu asked for it): longitude, latitude s32 (degrees x 2^32 / 360), the kind of fix (4 seen, with 7 and more satellites),
// two DOPs x 10, speed u16 cm/s, heading (256 = a turn, counter-clockwise), height u16, UTC year u16, month, day, h, min, s.
// The text (/fs/ram3/nbt-aa-motion), one record a line, times CLOCK_MONOTONIC ms, the last 1.5 s (and the
// last direction however old), the oldest first:
//   f / r <ms> <left> <right>   d <ms> <direction>   y <ms> <millidegrees a second>
//   n <ms> <latitude x 1e7> <longitude x 1e7> <cm/s> <heading> <DOP x 10> <the receiver's UTC time, seconds of the day>, the
//   last one only; a message can come more than a second late, its own time tells
// Every message comes once per receiver, some far more often than needed: at most one of a kind every kEveryMs.
// Pure, host-tested (test_motion_feed_host.cpp).
#ifndef NBT_MOTION_FEED_HPP
#define NBT_MOTION_FEED_HPP

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

namespace motion {

enum { kKinds = 5, kRing = 256, kEveryMs = 40, kKeepMs = 1500 };
enum { kFront, kRear, kDirection, kReverseGear, kYaw };

struct Record { long long ms; char k; long a, b; };
struct Kind { unsigned seen, odd, win; long long last; uint16_t src, dst; };   // odd: another length, or invalid
struct Fix { long long ms; int32_t lat, lon; unsigned speed, heading, dop, kind, utc; };   // lat, lon as they came
struct Feed {
    Record r[kRing];
    unsigned n;
    Record dir;                     // the last direction: it comes only when it changes, so it stays in the text
    Kind kind[kKinds];
    unsigned other;                 // messages of other functions of the block
    Fix fix;                        // the GPS receiver's last message, with or without a position
};

inline const char* name(int k) {
    static const char* const t[kKinds] = {"front wheels CA1", "rear wheels CA2", "direction 626", "reverse gear 22C",
                                          "yaw rate 624"};
    return t[k];
}
inline int kindOf(uint16_t fkt) {
    return fkt == 0xCA1 ? kFront : fkt == 0xCA2 ? kRear : fkt == 0x626 ? kDirection : fkt == 0x22C ? kReverseGear :
           fkt == 0x624 ? kYaw : -1;
}
// one Status of 05/00; true when its kind is heard for the first time (the caller logs it)
inline bool take(Feed& f, uint16_t fkt, uint16_t src, uint16_t dst, const uint8_t* d, size_t len, long long now) {
    static const size_t want[kKinds] = {10, 6, 1, 1, 2};
    const int k = kindOf(fkt);
    if (k < 0) { ++f.other; return false; }
    Kind& q = f.kind[k];
    const bool first = !q.seen++;
    q.src = src;
    q.dst = dst;
    if (len != want[k]) { ++q.odd; return first; }
    if (!first && now - q.last < kEveryMs) return false;
    Record e = {now, 0, 0, 0};
    if (k == kFront || k == kRear) {
        e.k = k == kFront ? 'f' : 'r';
        e.a = d[0] << 8 | d[1];
        e.b = d[2] << 8 | d[3];
        if (e.a == 0xFFFF || e.b == 0xFFFF) { ++q.odd; return first; }
    } else if (k == kYaw) {
        const long raw = d[0] << 8 | d[1];
        if (raw == 0xFFFF) { ++q.odd; return first; }
        e.k = 'y';
        e.a = (raw - 32768) * 5;
    } else if (k == kDirection) {
        if (d[0] != 1 && d[0] != 2) { ++q.odd; return first; }
        e.k = 'd';
        e.a = d[0];
        f.dir = e;
    }
    q.last = now;
    ++q.win;
    if (e.k) f.r[f.n++ % kRing] = e;
    return first;
}
// one Status of 52/00 fkt 440; false when it is none
inline bool takeFix(Feed& f, const uint8_t* d, size_t len, long long now) {
    if (len != 23) return false;
    const Fix x = {now, (int32_t)((uint32_t)d[4] << 24 | d[5] << 16 | d[6] << 8 | d[7]),
                   (int32_t)((uint32_t)d[0] << 24 | d[1] << 16 | d[2] << 8 | d[3]), (unsigned)(d[11] << 8 | d[12]), d[13], d[10], d[8],
                   d[20] * 3600u + d[21] * 60u + d[22]};
    if (!f.fix.ms || now - f.fix.ms >= 500 || x.utc != f.fix.utc) f.fix = x;   // also the copies for other receivers
    return true;
}
inline size_t text(const Feed& f, char* out, size_t size, long long now) {
    size_t n = 0;
    out[0] = 0;
    if (f.dir.k && now - f.dir.ms > kKeepMs) n = (size_t)snprintf(out, size, "d %lld %ld\n", f.dir.ms, f.dir.a);
    for (unsigned i = f.n > (unsigned)kRing ? f.n - kRing : 0; i != f.n && n + 48 < size; ++i) {
        const Record& e = f.r[i % kRing];
        if (now - e.ms > kKeepMs) continue;
        n += e.k == 'f' || e.k == 'r' ? (size_t)snprintf(out + n, size - n, "%c %lld %ld %ld\n", e.k, e.ms, e.a, e.b)
                                      : (size_t)snprintf(out + n, size - n, "%c %lld %ld\n", e.k, e.ms, e.a);
    }
    if (f.fix.ms && f.fix.kind == 4 && now - f.fix.ms <= kKeepMs && n + 80 < size)
        n += (size_t)snprintf(out + n, size - n, "n %lld %.0f %.0f %u %u %u %u\n", f.fix.ms, f.fix.lat * (360e7 / 4294967296.0),
                              f.fix.lon * (360e7 / 4294967296.0), f.fix.speed, f.fix.heading, f.fix.dop, f.fix.utc);
    return n;
}
// what answers on this car, for the log: "front wheels CA1 10.2/s (3002 -> 200C), ... not seen"
inline void report(Feed& f, char* out, size_t size, long long windowMs) {
    size_t n = 0;
    out[0] = 0;
    for (int k = 0; k < kKinds && n < size; ++k) {
        Kind& q = f.kind[k];
        if (!q.seen) n += (size_t)snprintf(out + n, size - n, "%s%s not seen", k ? ", " : "", name(k));
        else n += (size_t)snprintf(out + n, size - n, "%s%s %.1f/s (%04X -> %04X%s)", k ? ", " : "", name(k),
                                   windowMs > 0 ? q.win * 1000.0 / windowMs : 0.0, q.src, q.dst,
                                   q.odd ? ", some not valid" : "");
        q.win = 0;
    }
    if (n < size) snprintf(out + n, size - n, "; %u other messages of 05/00", f.other);
}

}   // namespace motion

#endif
