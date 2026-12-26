/* Host test of the drive played back to the phone (cp_replay.c), as the Android Auto session calls it: with its own
 * word on whether the car moves (replay_car_moves) and a clock of the test's. nbt_carplay's use of the same player is
 * in test_loc_feed_host.c.
 * SPDX-License-Identifier: GPL-3.0-only
 *
 *   mkdir -p /tmp/rp && gcc -std=gnu99 -Wall -Wextra -Isrc/carplay -DLOC_RAM='"/tmp/rp"' \
 *       src/carplay/test_replay_host.c src/carplay/cp_replay.c -lm -o test_replay && ./test_replay   (exit 0 = passed)
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "cp_replay.h"

static int g_failed, g_checks;
static char g_said[8192];

static void check(const char* what, int ok)
{
    ++g_checks;
    if (!ok) {
        ++g_failed;
        printf("FAILED: %s\n", what);
    }
}

static void line(const char* text)
{
    snprintf(g_said + strlen(g_said), sizeof(g_said) - strlen(g_said), "%s\n", text);
}

static void text_file(const char* name, const char* text)
{
    char path[300];
    FILE* f;
    snprintf(path, sizeof(path), LOC_RAM "/%s", name);
    f = fopen(path, "w");
    fputs(text, f);
    fclose(f);
}

static double status_of(const char* key)   /* the number behind "\nkey=" (or "key=" at the start) */
{
    static char b[600];
    FILE* f = fopen(LOC_RAM "/nbt-aa-location-replay-status", "r");
    const size_t n = f ? fread(b + 1, 1, sizeof(b) - 2, f) : 0;
    const char* p;
    if (f)
        fclose(f);
    b[0] = '\n';
    b[n + 1] = 0;
    p = strstr(b, key);
    return p ? atof(p + strlen(key)) : -1;
}

static int status_has(const char* text)
{
    static char b[600];
    FILE* f = fopen(LOC_RAM "/nbt-aa-location-replay-status", "r");
    const size_t n = f ? fread(b, 1, sizeof(b) - 1, f) : 0;
    if (f)
        fclose(f);
    b[n] = 0;
    return strstr(b, text) != 0;
}

int main(void)
{
    struct replay_fix f;
    long long now = 100000;
    memset(&f, 0, sizeof(f));
    unlink(LOC_RAM "/nbt-aa-location-replay");
    unlink(LOC_RAM "/nbt-aa-location-replay-factor");
    unlink(LOC_RAM "/nbt-aa-location-replay-status");

    /* the car's word, from the plugin's vehicle file */
    check("no record: it stands", !replay_car_moves(""));
    check("speed 0: it stands", !replay_car_moves("g 100 4\ns 100 0\n"));
    check("a speed: it moves", replay_car_moves("s 100 0\ns 200 2500\nw 200 1 2 3 4\n"));
    check("the newest record counts", !replay_car_moves("s 300 0\ns 200 2500\n"));
    check("another record's number is no speed", !replay_car_moves("x 100 2500\ng 5 3\n"));

    /* no drive */
    check("no file: nothing", !replay_poll(now, 0, "the phone", line, &f) && !g_said[0]);

    /* a drive: north at 10 m/s, then east; rubbish, a point out of range and one back in time are left out */
    text_file("nbt-aa-location-replay", "# a test\n0 45.0 25.0 10 0 50\nrubbish\n5 95.0 25.0 10 0\n10 45.001 25.0 10 0 50\n"
                                        "8 45.5 25.5 10 0\n20 45.001 25.001 10 90 0\n");
    check("started", replay_poll(now, 0, "the phone", line, &f) == 1);
    check("the log names the phone and no position",
          strstr(g_said, "REPLAY: a drive of 3 points, 20 s, to the phone instead of the car's position") && !strstr(g_said, "45.0"));
    check("at its start", f.lat_e7 == 450000000 && f.lon_e7 == 250000000 && f.speed == 10 && f.course == 0);
    now += 5000;
    check("plays", replay_poll(now, 0, "the phone", line, &f) == 1);
    check("half way to the second point", f.lat_e7 == 450005000 && f.lon_e7 == 250000000);
    check("the status: playing, where and how fast",
          status_has("state=playing") && fabs(status_of("\nt=") - 5) < 0.01 && status_of("\ntotal=") == 20 &&
              fabs(status_of("\nlat=") - 45.0005) < 1e-7 && status_of("\nkmh=") == 36 && status_of("\nfactor=") == 1);
    now += 10000;
    replay_poll(now, 0, "the phone", line, &f);
    check("on the second stretch: east, with the course of the point behind", f.lat_e7 == 450010000 && f.lon_e7 == 250005000 && f.course == 0);
    check("the road's limit is said", strstr(g_said, "the road's limit is 50 km/h") && !strstr(g_said, "limit is not known"));

    /* the factor, live */
    text_file("nbt-aa-location-replay-factor", "2\n");
    now += 1000;
    replay_poll(now, 0, "the phone", line, &f);
    check("twice as fast: 2 s of the drive in 1 s, its speed too", f.lon_e7 == 250007000 && f.speed == 20 &&
                                                                       strstr(g_said, "REPLAY: 2 times as fast"));
    text_file("nbt-aa-location-replay-factor", "99\n");
    now += 1000;
    replay_poll(now, 0, "the phone", line, &f);
    check("a factor out of range is 1", f.lon_e7 == 250008000 && f.speed == 10);
    unlink(LOC_RAM "/nbt-aa-location-replay-factor");

    /* the end */
    now += 60000;
    check("still given at the end", replay_poll(now, 0, "the phone", line, &f) == 1);
    check("the end: the last point, standing", f.lat_e7 == 450010000 && f.lon_e7 == 250010000 && f.speed == 0 &&
                                                   strstr(g_said, "REPLAY: the end of the drive") && status_has("state=end"));
    check("the last point's course, and its limit said when it changed", f.course == 90 && strstr(g_said, "limit is not known"));

    /* the car moves: over, and the car's own position again */
    now += 1000;
    check("the car moves: no point any more", !replay_poll(now, 1, "the phone", line, &f));
    check("the car moves: said and in the status", strstr(g_said, "REPLAY over (the car moves)") &&
                                                       status_has("state=stopped") && status_has("why=the car moves"));
    check("the car moves: the drive's file is removed, for the phone's next connection", access(LOC_RAM "/nbt-aa-location-replay", F_OK) != 0);
    now += 1000;
    check("it stands again: the old drive does not come back", !replay_poll(now, 0, "the phone", line, &f));

    /* a new drive while the car moves is refused; the same file is not tried again */
    g_said[0] = 0;
    text_file("nbt-aa-location-replay", "0 45.0 25.0 10 0\n10 45.001 25.0 10 0\n");
    now += 1000;
    check("a new drive while it moves: refused", !replay_poll(now, 1, "the phone", line, &f) && strstr(g_said, "REPLAY refused: the car moves"));
    check("refused: its file is removed too", access(LOC_RAM "/nbt-aa-location-replay", F_OK) != 0);
    now += 1000;
    check("and not started later by itself", !replay_poll(now, 0, "the phone", line, &f));

    /* a new drive, then its file removed */
    g_said[0] = 0;
    text_file("nbt-aa-location-replay", "0 -33.5 -70.5 5 180\n10 -33.5001 -70.5 5 180\n30 -33.5002 -70.5 5 180\n");
    now += 1000;
    check("a new drive from its start, south of the equator",
          replay_poll(now, 0, "the phone", line, &f) == 1 && f.lat_e7 == -335000000 && f.lon_e7 == -705000000 && f.course == 180);
    unlink(LOC_RAM "/nbt-aa-location-replay");
    now += 1000;
    check("its file removed: over", !replay_poll(now, 0, "the phone", line, &f) && strstr(g_said, "REPLAY over (its file was removed)") &&
                                        status_has("state=stopped"));

    /* a file without points */
    g_said[0] = 0;
    text_file("nbt-aa-location-replay", "# nothing\nrubbish\n");
    now += 1000;
    check("no points: nothing played", !replay_poll(now, 0, "the phone", line, &f) && strstr(g_said, "REPLAY: no points"));
    unlink(LOC_RAM "/nbt-aa-location-replay");
    unlink(LOC_RAM "/nbt-aa-location-replay-status");

    printf("%d checks, %d failed\n", g_checks, g_failed);
    return g_failed != 0;
}
