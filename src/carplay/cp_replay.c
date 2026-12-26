/* A drive played back to the phone, parked: the web page's Route Simulation (nbt_remote) and scripts/fake_drive.py
 * (user 2026-12-18, car tested that the iPhone takes our position; an Android phone: car 2026-12-26).
 * SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu
 * (license and the section 7 permission for the head unit's libraries: NOTICE.md, "GPLv3 parts")
 *
 * While /fs/ram3/nbt-aa-location-replay is there, its points go to the phone instead of the car's position, in real time
 * from when the file appeared (or changed); at its end the last point, standing. Lines
 * "<s from the start> <lat> <lon> <m/s> <course, degrees clockwise> [<the road's limit, km/h; 0 not known>]", "#" a
 * comment. Only while the car stands: should it move, the playback stops (one that comes while it moves is refused) and
 * the file is removed: it would start at the phone's next connection, standing somewhere else. The log has its
 * progress and the road's limit at each change (to set against the speed sign read off Waze's picture), never a
 * position.
 * REPLAY_FACTOR is read at every poll: the drive goes on that many times faster from then on (its speeds too).
 * REPLAY_STATUS has, each second while a drive is there, "state=playing|end|stopped", "t=", "total=", "lat=", "lon=",
 * "kmh=", "factor=", "why=" for the page's map: a position, so in RAM only and never in the log.
 *
 * One player for both phones: nbt_carplay's location feed (cp_loc_feed.c) and the Android Auto session
 * (src/android_auto/aa_video_capture.cpp, car_position) call replay_poll(); each says whether the car moves and
 * sends the point its own way. It was cp_loc_feed.c's until 2026-12-26. Tests: test_loc_feed_host.c (through
 * nbt_carplay's feed), test_replay_host.c.
 */
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "cp_replay.h"

#ifndef LOC_RAM
#define LOC_RAM "/fs/ram3"
#endif
#define REPLAY_FILE LOC_RAM "/nbt-aa-location-replay"
#define REPLAY_FACTOR LOC_RAM "/nbt-aa-location-replay-factor"   /* how fast it plays: 0.1 .. 20, 1 when absent */
#define REPLAY_STATUS LOC_RAM "/nbt-aa-location-replay-status"   /* where it is, for the web page (RAM only) */


enum { REPLAY_MAX = 20000 };   /* points: five and a half hours at one a second */
struct rp_point { double t, lat, lon, v, c; int lim; };
static struct rp_point* g_rp;
static unsigned g_rpn, g_rpi;     /* the points, the one before now */
static long long g_rp_start;      /* when the playback began (monotonic ms); 0: none plays */
static time_t g_rp_mtime;
static off_t g_rp_size;
static int g_rp_lim, g_rp_end;
static long long g_rp_said, g_rp_at, g_rp_written;   /* the last poll that moved it on, the status last written */
static double g_rp_t, g_rp_factor = 1;                /* where in the drive (its seconds), how fast it goes */
static const char* g_rp_why = "";                      /* why it stopped, for the status */
static struct replay_fix g_fix;                        /* the point given last */
static int g_on;                                       /* a drive plays: g_fix goes out instead of the car's position */
static void (*g_line)(const char* text);

static void out(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
static void out(const char* fmt, ...)
{
    char b[300];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof(b), fmt, ap);
    va_end(ap);
    if (g_line)
        g_line(b);
}

static int text_read(const char* path, char* b, unsigned size)
{
    FILE* f = fopen(path, "rb");
    const size_t n = f ? fread(b, 1, size - 1, f) : 0;
    if (f)
        fclose(f);
    b[n] = 0;
    return f ? (int)n : -1;
}

static unsigned replay_load(void)
{
    char line[256];
    FILE* f = fopen(REPLAY_FILE, "r");
    unsigned n = 0;
    if (!f)
        return 0;
    if (!g_rp)
        g_rp = (struct rp_point*)malloc(REPLAY_MAX * sizeof(*g_rp));
    while (g_rp && n < REPLAY_MAX && fgets(line, sizeof(line), f)) {
        struct rp_point p;
        p.lim = 0;
        if (line[0] == '#' || sscanf(line, "%lf %lf %lf %lf %lf %d", &p.t, &p.lat, &p.lon, &p.v, &p.c, &p.lim) < 5)
            continue;
        if (fabs(p.lat) > 89 || fabs(p.lon) > 180 || p.v < 0 || (n && p.t <= g_rp[n - 1].t))
            continue;
        g_rp[n++] = p;
    }
    fclose(f);
    return n;
}

/* REPLAY_STATUS, at most once a second (and at once with force): the drive's state and where it is */
static void replay_status(long long now, int force, const char* state, double lat, double lon, double kmh)
{
    char b[300];
    FILE* f;
    int n, whole;
    if (!force && now - g_rp_written < 1000)
        return;
    g_rp_written = now;
    n = snprintf(b, sizeof(b), "state=%s\nt=%.1f\ntotal=%.1f\nlat=%.7f\nlon=%.7f\nkmh=%.1f\nfactor=%.2f\nwhy=%s\n", state, g_rp_t,
                 g_rpn ? g_rp[g_rpn - 1].t : 0.0, lat, lon, kmh, g_rp_factor, g_rp_why);
    f = fopen(REPLAY_STATUS ".tmp", "wb");
    if (!f)
        return;
    whole = fwrite(b, 1, (size_t)n, f) == (size_t)n;
    if (fclose(f) || !whole)
        unlink(REPLAY_STATUS ".tmp");
    else
        rename(REPLAY_STATUS ".tmp", REPLAY_STATUS);
}

static void replay_stop(long long now, const char* why)
{
    if (g_rp_start) {
        out("REPLAY over (%s): the car's own position again", why);
        g_rp_why = why;
        replay_status(now, 1, "stopped", g_fix.lat_e7 / 1e7, g_fix.lon_e7 / 1e7, 0);
    }
    g_rp_start = 0;
    g_on = 0;
}

static void play(long long now, int moves, const char* phone)
{
    struct stat st;
    double t, w;
    struct rp_point a, b;
    if (stat(REPLAY_FILE, &st) != 0) {
        replay_stop(now, "its file was removed");
        g_rp_mtime = 0;
        g_rp_size = 0;
        return;
    }
    if (st.st_mtime != g_rp_mtime || st.st_size != g_rp_size) {   /* a new drive: from its start */
        g_rp_mtime = st.st_mtime;
        g_rp_size = st.st_size;
        g_rpn = replay_load();
        g_rpi = 0;
        g_rp_lim = -1;
        g_rp_end = 0;
        if (!g_rpn) {
            out("REPLAY: no points in " REPLAY_FILE);
            replay_stop(now, "no points");
            return;
        }
        if (moves) {
            out("REPLAY refused: the car moves");
            unlink(REPLAY_FILE);   /* as below: not at the phone's next connection either */
            return;
        }
        g_rp_start = g_rp_at = now;
        g_rp_said = now;
        g_rp_t = g_rp[0].t;
        g_rp_why = "";
        out("REPLAY: a drive of %u points, %.0f s, to %s instead of the car's position (TEST)", g_rpn, g_rp[g_rpn - 1].t,
            phone);
    }
    if (!g_rp_start)
        return;
    if (moves) {   /* never while really driving */
        replay_stop(now, "the car moves");
        unlink(REPLAY_FILE);   /* or it would start again when the phone comes back while the car stands somewhere */
        return;
    }
    {   /* the factor, live: the drive moves on that much faster from now on */
        char fb[32];
        double f = text_read(REPLAY_FACTOR, fb, sizeof(fb)) > 0 ? atof(fb) : 1;
        if (f < 0.1 || f > 20)
            f = 1;
        if (f != g_rp_factor)
            out("REPLAY: %.2g times as fast from %.0f s", f, g_rp_t);
        g_rp_factor = f;
    }
    g_rp_t += (double)(now - g_rp_at) / 1000.0 * g_rp_factor;
    g_rp_at = now;
    t = g_rp_t;
    while (g_rpi + 1 < g_rpn && g_rp[g_rpi + 1].t <= t)
        ++g_rpi;
    a = g_rp[g_rpi];
    if (g_rpi + 1 >= g_rpn || t < a.t) {   /* the end (or before the first point): standing there */
        b = a;
        w = 0;
        if (g_rpi + 1 >= g_rpn) {
            a.v = 0;
            if (!g_rp_end)
                out("REPLAY: the end of the drive, standing there until its file is removed");
            g_rp_end = 1;
        }
    } else {
        b = g_rp[g_rpi + 1];
        w = (t - a.t) / (b.t - a.t);
    }
    g_fix.lat_e7 = (int)floor((a.lat + (b.lat - a.lat) * w) * 1e7 + 0.5);
    g_fix.lon_e7 = (int)floor((a.lon + (b.lon - a.lon) * w) * 1e7 + 0.5);
    g_fix.speed = a.v * g_rp_factor;
    g_fix.course = a.c;
    g_on = 1;
    if (a.lim != g_rp_lim) {
        g_rp_lim = a.lim;
        if (a.lim > 0)
            out("REPLAY at %.0f s: the road's limit is %d km/h (OpenStreetMap)", t, a.lim);
        else
            out("REPLAY at %.0f s: the road's limit is not known", t);
    }
    if (now - g_rp_said >= 30000 && !g_rp_end) {
        g_rp_said = now;
        out("REPLAY %.0f of %.0f s, %.0f km/h", t, g_rp[g_rpn - 1].t, a.v * g_rp_factor * 3.6);
    }
    replay_status(now, 0, g_rp_end ? "end" : "playing", g_fix.lat_e7 / 1e7, g_fix.lon_e7 / 1e7,
                  g_fix.speed * 3.6);
}

int replay_poll(long long now, int moves, const char* phone, void (*line)(const char* text), struct replay_fix* fix)
{
    g_line = line;
    play(now, moves, phone);
    if (g_on && fix)
        *fix = g_fix;
    return g_on;
}

int replay_car_moves(const char* vehicle)
{
    long long newest = -1, at;
    long mm = 0, v;
    const char* p = vehicle;
    while (p && *p) {
        if (sscanf(p, "s %lld %ld", &at, &v) == 2 && at >= newest) {
            newest = at;
            mm = v;
        }
        p = strchr(p, '\n');
        p = p ? p + 1 : 0;
    }
    return newest >= 0 && mm > 0;
}
