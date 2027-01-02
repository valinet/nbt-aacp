/* aa_track.h: the car's position for Android Auto from its GPS receiver, and from wheels and yaw rate without one.
 * SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu
 *
 * iDrive's navigation.GPSPosition is where BMW's navigation takes the car to be, already moved onto a street of its map:
 * on an F10 with NBT_H14174A (2026-12-31) 28 m off in the middle and 587 m at most while driving, where the receiver
 * itself was 4 m and 13 m off, against the phone's GPS. nbt_knob has the receiver's own position sent (motion_feed.hpp, the
 * record "n" of nbt-aa-motion). nbt_carplay's dead reckoning (cp_dr.c) learns the wheels and the yaw rate from it and goes
 * on from its last position in a tunnel or a garage.
 * Pure: no files, no clock, no log; plain C that compiles as C++ too. Host test: test_aa_track_host.cpp.
 */
#ifndef NBT_AA_TRACK_H
#define NBT_AA_TRACK_H

#include <math.h>
#include <stdio.h>
#include <string.h>
#ifdef __cplusplus
extern "C" {
#endif
#include "../carplay/cp_location.h"
#ifdef __cplusplus
}
#endif

enum {
    AT_LAG_MS = 500,       /* how old the receiver's position is when it comes, against the phone's GPS */
    AT_FRESH_MS = 3500,    /* it comes once a second */
    AT_STUCK_TICKS = 1000, /* 10 to 20 m */
    AT_WAIT_MS = 600,      /* a position waits this long for the wheels' records (cp_location.c, DR_WAIT_MS) */
    AT_LATE_MS = 5000,     /* further off: another clock, not a late message */
    AT_LATE_MIN_MS = 300,  /* as much is a late message or another clock, less is how they come */
    AT_LATE_ROW = 3,       /* more late ones in a row: another clock */
    AT_MAP_MS = 5000,      /* no position for so long: BMW's navigation is better than none */
    AT_STILL_MS = 1000     /* before the yaw rate's zero is taken (cp_dr.c, STILL_MS) */
};
#define AT_M_PER_DEG 111194.93
#define AT_RAD 0.017453292519943295
#define AT_K_HEADING 0.3     /* chosen on two recorded days, 2026-12-31 and 2027-01-01 */
#define AT_K_DRIFT 0.005

struct aa_track {
    struct loc car;        /* fix, fix_at: the receiver's last position */
    long long seen;        /* the last record "n" */
    double accuracy;       /* of that position, metres */
    double ticks;          /* the wheels' (cp_dr.h) when that position first came */
    unsigned fixes;
    int utc;               /* of the last position, seconds of the day */
    double due;            /* when a position comes after its own time, ms: the usual, not the late ones */
    int late;              /* late ones in a row */
    long long out_at;      /* aa_track_out last had a position */
    /* the heading and what the yaw rate's zero is off while driving, from the receiver's course */
    int heading_known, moving, still_known;
    long long heading_at;
    double heading, turn, still, drift;
};

struct at_out { double lat, lon, course, speed, accuracy; };   /* degrees, m/s, metres */
enum at_from { AT_NEVER, AT_LOST, AT_GPS, AT_WHEELS, AT_MAP };

static inline void aa_track_init(struct aa_track* t)
{
    struct dr_config cfg = DR_DEFAULTS;
    cfg.steady_mps = 5;    /* the delay is known (at_receiver): it need not be the same at both ends */
    cfg.min_ratios = 5;
    cfg.cal_path_m = 60;    /* a town drive has few long even stretches */
    memset(t, 0, sizeof(*t));
    loc_init(&t->car, &cfg);
    t->utc = -1;
}

/* When that position was taken. Mostly AT_LAG_MS before it came, but a message can be late (an F10, 2027-01-01: 7 of 1687 by
 * more than 0.6 s, one by 1.7 s at 115 km/h: 46 m back and forth); the receiver's own time has whole seconds and no delay.
 * Its clock can be set as well, back by some seconds: then it goes back, or if messages were missing all of them are late. */
static inline long long at_taken(struct aa_track* t, long long at, int utc)
{
    const double came = fmod((double)at - utc * 1000.0, 86400000.0);
    double late = came - t->due;
    if (late > 43200000)
        late -= 86400000;
    else if (late < -43200000)
        late += 86400000;
    t->late = late > AT_LATE_MIN_MS ? t->late + 1 : 0;
    /* the first one, or a clock that stands or was set; past midnight is no step back */
    if ((utc <= t->utc && t->utc - utc < 43200) || fabs(late) > AT_LATE_MS || t->late > AT_LATE_ROW) {
        t->due = came;
        t->late = 0;
        late = 0;
    } else
        t->due += late < 0 ? late / 4 : fmin(late, 5);
    t->utc = utc;
    return at - AT_LAG_MS - (late > 0 ? (long long)late : 0);
}

/* The yaw rate's zero. cp_dr.c takes it while the car stands, but this one is off only while driving (an F10: 0.000
 * standing, 0.02 to 0.08 degrees a second driving, 5 degrees in a minute without GPS). Standing, cp_dr.c has its own back.
 * Until the car has stood once, drift is all it is off. */
static inline void at_zero(struct aa_track* t)
{
    struct dr* d = &t->car.dr;
    const int moving = d->wheel_at - d->moved_at < AT_STILL_MS;
    if (moving && !t->moving) {
        if (d->bias_known && !t->still_known) {
            t->still_known = 1;
            t->drift -= d->bias;
        }
        t->still = d->bias;
    }
    if (moving)
        d->bias = t->still + t->drift;
    else if (t->moving)
        d->bias = t->still;
    t->moving = moving;
}

/* The course at a position: the receiver's comes in steps of 1.4 degrees and is unsteady, the yaw rate is smooth but
 * drifts. What the two disagree by corrects the heading quickly and the zero slowly. */
static inline double at_course(struct aa_track* t, long long at, double speed, double course)
{
    struct dr* d = &t->car.dr;
    const unsigned n = d->hist_n < DR_HISTORY ? d->hist_n : DR_HISTORY;
    const long long dt = at - t->heading_at;
    const double most = t->still_known ? 0.5 : 2;
    double turn = d->turn, off;
    unsigned i;
    if (speed < d->cfg.min_mps || d->reverse || !d->sign || !d->yaw_known || at - d->yaw_at > AT_STILL_MS) {
        t->heading_known = 0;
        return course;
    }
    for (i = 1; i <= n && d->hist[(d->hist_n - i) % DR_HISTORY].at >= at; ++i)
        turn = d->hist[(d->hist_n - i) % DR_HISTORY].turn;
    if (t->heading_known && dt > 0 && dt <= AT_FRESH_MS) {
        t->heading -= (turn - t->turn) * d->sign;
        off = fmod(course - t->heading + 900, 360) - 180;
        if (fabs(off) < 15) {
            t->heading += AT_K_HEADING * off;
            t->drift = fmax(-most, fmin(most, t->drift + AT_K_DRIFT * off * d->sign * 1000 / (double)dt));
        } else
            t->heading = course;
    } else
        t->heading = course;
    t->heading = fmod(t->heading + 360, 360);
    t->turn = turn;
    t->heading_at = at;
    t->heading_known = 1;
    return t->heading;
}

static inline void at_receiver(struct aa_track* t, const char* line)
{
    struct loc* l = &t->car;
    long long at;
    int lat, lon, speed, heading, dop, utc;
    if (sscanf(line, "n %lld %d %d %d %d %d %d", &at, &lat, &lon, &speed, &heading, &dop, &utc) != 7 || at <= t->seen)
        return;
    t->seen = at;
    at = at_taken(t, at, utc);
    if (lat < -900000000 || lat > 900000000 || lon < -1800000000 || lon > 1800000000 || (!lat && !lon))
        return;
    if (t->fixes && at <= l->fix_at)
        return;
    if (!t->fixes || lat != l->fix.lat_e7 || lon != l->fix.lon_e7)
        t->ticks = l->dr.ticks;
    else if (l->dr.ticks - t->ticks > AT_STUCK_TICKS)
        return;   /* the car drove on and it did not (standing or creeping it stays the same): not a new position */
    if (l->dr_fix.at)
        loc_update(l, l->dr_fix.at + AT_WAIT_MS);   /* the one before still waits */
    l->fix.lat_e7 = lat;
    l->fix.lon_e7 = lon;
    l->fix.speed = speed / 100.0;
    l->fix.course = l->course = at_course(t, at, l->fix.speed, fmod(360 - heading * 360.0 / 256, 360));   /* counter-clockwise */
    l->fix_at = l->dr_fix.at = at;
    l->dr_fix.f = l->fix;
    l->fix_known = 1;
    t->accuracy = dop > 10 ? 0.5 * dop : 5;
    ++t->fixes;
}

/* the text of nbt-aa-motion or nbt-aa-vehicle */
static inline void aa_track_records(struct aa_track* t, const char* text)
{
    const char* p;
    loc_records(&t->car, text);   /* skips the records it does not know */
    at_zero(t);
    for (p = text; p; p = strchr(p, '\n') ? strchr(p, '\n') + 1 : 0)
        if (*p == 'n')
            at_receiver(t, p);
}

/* where the car is; AT_NEVER: the receiver never gave a position, AT_LOST: it did, but where the car went since is not
 * known, AT_MAP: so for AT_MAP_MS; *o only for the other two */
static inline enum at_from aa_track_out(struct aa_track* t, long long now, struct at_out* o)
{
    struct loc* l = &t->car;
    const long long age = now - l->fix_at;
    const enum loc_state state = loc_update(l, now);
    if (!t->fixes)
        return AT_NEVER;
    o->accuracy = t->accuracy;
    if (dr_ready(&l->dr, now, 0)) {
        struct dr_out p;
        dr_position(&l->dr, now, &p);
        o->lat = p.lat;
        o->lon = p.lon;
        o->course = p.course;
        o->speed = p.speed;
        t->out_at = now;
        if (age <= AT_FRESH_MS)
            return AT_GPS;
        o->accuracy += 0.03 * l->dr.since_m;
        return AT_WHEELS;
    }
    if (age > AT_FRESH_MS && state != LOC_HELD)
        return now - t->out_at > AT_MAP_MS ? AT_MAP : AT_LOST;
    t->out_at = now;
    o->lat = l->fix.lat_e7 * 1e-7;
    o->lon = l->fix.lon_e7 * 1e-7;
    o->course = l->fix.course;
    o->speed = age <= AT_FRESH_MS ? l->fix.speed : 0;
    if (o->speed > 1) {   /* where it is by now */
        const double m = o->speed * (double)age / 1000.0;
        o->lat += m * cos(o->course * AT_RAD) / AT_M_PER_DEG;
        o->lon += m * sin(o->course * AT_RAD) / (AT_M_PER_DEG * cos(o->lat * AT_RAD));
    }
    return AT_GPS;
}

#endif
