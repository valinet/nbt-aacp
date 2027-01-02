/* Host test of day_night.h: aa_video_capture.cpp's car_night with the shared rule answers as it did before it, for
 * every kind of the two files' text; and Automatic: what the plugin makes of the car's signal and the headlights, and when.
 * SPDX-License-Identifier: GPL-3.0-only
 *
 *   gcc -std=gnu99 -Wall -Wextra -fsanitize=address,undefined -Isrc/android_auto \
 *       src/android_auto/test_day_night_host.c -o test_day_night && ./test_day_night
 *   g++ -std=gnu++98 -Wall -Wextra -x c++ -Isrc/android_auto src/android_auto/test_day_night_host.c -o test_day_night
 *
 * car_night before the rule moved (old_car_night) and with it (new_car_night), each a copy of that function with its
 * two paths as arguments and open() counted: on real files in a temporary folder, every scheme text against every
 * headlights text (none, an empty file, a folder, the words, the key cut at the buffer's end, numbers in all forms),
 * then 20000 random pairs. Exit 0 = the same answer everywhere, and the headlights file opened only when the old one
 * opened it.
 */
#include "day_night.h"

#include <fcntl.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

static int g_opens;
static int counted_open(const char* path, int flags)
{
    ++g_opens;
    return open(path, flags);
}

/* aa_video_capture.cpp car_night as it was (its constants the arguments) */
static int old_car_night(const char* kColorSchemeFile, const char* kHeadlightsFile)
{
    char b[96];
    {
        const int cfd = counted_open(kColorSchemeFile, O_RDONLY);
        if (cfd >= 0) {
            const ssize_t cn = read(cfd, b, sizeof(b) - 1);
            close(cfd);
            if (cn > 0) {
                b[cn] = 0;
                if (!strncmp(b, "night", 5)) return 1;
                if (!strncmp(b, "day", 3)) return 0;
            }
        }
    }
    const int fd = counted_open(kHeadlightsFile, O_RDONLY);
    if (fd < 0)
        return -1;
    const ssize_t n = read(fd, b, sizeof(b) - 1);
    close(fd);
    if (n <= 0)
        return -1;
    b[n] = 0;
    const char* p = strstr(b, "\"headlights\":");
    if (!p)
        return -1;
    p += 13;
    if (*p < '0' || *p > '9')
        return -1;
    return atoi(p) != 0 ? 1 : 0;
}

/* and as it is now */
static int new_car_night(const char* kColorSchemeFile, const char* kHeadlightsFile)
{
    char b[NBT_DAY_NIGHT_TEXT];
    {
        const int cfd = counted_open(kColorSchemeFile, O_RDONLY);
        if (cfd >= 0) {
            const ssize_t cn = read(cfd, b, sizeof(b) - 1);
            close(cfd);
            if (cn > 0) {
                b[cn] = 0;
                const int forced = nbt_day_night(b, 0);
                if (forced >= 0) return forced;
            }
        }
    }
    const int fd = counted_open(kHeadlightsFile, O_RDONLY);
    if (fd < 0)
        return -1;
    const ssize_t n = read(fd, b, sizeof(b) - 1);
    close(fd);
    if (n <= 0)
        return -1;
    b[n] = 0;
    return nbt_day_night(0, b);
}

/* a file's content: missing (FILE_NONE), a folder in its place (FILE_DIR), else len bytes of text (NULs too) */
enum { FILE_NONE = -1, FILE_DIR = -2 };
static void put(const char* path, const char* text, int len)
{
    unlink(path);
    rmdir(path);
    if (len == FILE_NONE)
        return;
    if (len == FILE_DIR) {
        mkdir(path, 0700);
        return;
    }
    FILE* f = fopen(path, "wb");
    if (f) {
        fwrite(text, 1, (size_t)len, f);
        fclose(f);
    }
}

static int g_n, g_bad, g_answers[3];
static char g_scheme[80], g_lights[80];

static void compare(const char* s, int sl, const char* h, int hl, const char* what)
{
    put(g_scheme, s, sl);
    put(g_lights, h, hl);
    g_opens = 0;
    const int a = old_car_night(g_scheme, g_lights), old_opens = g_opens;
    g_opens = 0;
    const int b = new_car_night(g_scheme, g_lights);
    ++g_n;
    if (a != b || g_opens != old_opens) {
        ++g_bad;
        printf("FAIL %s: before %d (%d opens), now %d (%d opens)\n", what, a, old_opens, b, g_opens);
    }
    if (a >= -1 && a <= 1)
        ++g_answers[a + 1];
}

struct text {
    const char* s;
    int len;   /* -1: strlen; FILE_NONE / FILE_DIR as put() */
};

static int text_len(const struct text* t)
{
    return t->len == -1 ? (int)strlen(t->s) : t->len;
}

static void check(const char* what, int ok)
{
    ++g_n;
    if (!ok) {
        ++g_bad;
        printf("FAIL %s\n", what);
    }
}

/* the plugin (nightPoll, nightValue), a turn every 250 ms: the car's two values in, what nbt-aa-night says out */
static long long g_now, g_ms, g_key_ms;
static int g_signal, g_heads, g_says, g_night, g_ignition, g_days;   /* g_days: "day" told after night */
static void poll_now(void)
{
    if (g_says == g_night || nbt_day_night_waits(g_night, g_says, g_ignition, g_now - g_ms, g_now - g_key_ms))
        return;
    g_days += g_night > 0 && !g_says;
    g_night = g_says;
}
static void turns(long long ms)
{
    for (const long long end = g_now + ms; g_now < end; poll_now())
        g_now += 250;
}
static void value(int* which, int v)
{
    *which = v;
    g_says = nbt_day_night_by_car(g_signal, g_heads);
    g_ms = g_now;
    poll_now();
}
static void ignition_is(int on)
{
    g_ignition = on;
    g_key_ms = g_now;
    poll_now();
}
/* a start with the ignition on for long; the headlights' first value at once */
static void start(int heads)
{
    g_signal = g_heads = g_says = g_night = -1;
    g_ignition = 1;
    g_now += 100000;
    if (heads >= 0)
        value(&g_heads, heads);
    turns(3000);
    g_days = 0;
}
/* the phone, with that choice */
static int phone(const char* scheme)
{
    char b[32];
    snprintf(b, sizeof(b), "{\"headlights\":%d}\n", g_night);
    return nbt_day_night(scheme, g_night < 0 ? 0 : b);
}
static int phones(int automatic)
{
    return phone(0) == automatic && phone("auto\n") == automatic && phone("auto-sensor\n") == automatic &&
           phone("auto-parking\n") == automatic && phone("day\n") == 0 && phone("night\n") == 1;
}

static void chain(void)
{
    start(-1);
    check("nothing known: Automatic unknown, the two others as ever", phones(-1));
    start(1);
    check("no signal, low beam: night", phones(1));
    start(0);
    check("no signal, no low beam: day", phones(0));
    for (int heads = -1; heads < 3; ++heads) {
        check("the signal decides, whatever the headlights say", nbt_day_night_by_car(0, heads) == 0 && nbt_day_night_by_car(1, heads) == 1);
        check("no signal: the headlights as they are", nbt_day_night_by_car(-1, heads) == heads);
    }
    start(1);
    value(&g_signal, 0);
    turns(3000);
    check("the signal says day, low beam on: day", phones(0));
    start(0);
    value(&g_signal, 1);
    check("the signal says night, all off: night at once", phones(1));
}

static void waits(void)
{
    /* the source changes: no light phase, or one change */
    start(1);
    value(&g_signal, 1);
    turns(10000);
    check("night by the headlights, then the signal says night: never day", phones(1) && !g_days);
    start(1);
    value(&g_signal, 0);
    turns(1750);
    check("night by the headlights, then the signal says day: 2 s", phones(1));
    turns(250);
    check("... then day, once", phones(0) && g_days == 1);
    turns(10000);
    check("... and it stays", phones(0) && g_days == 1);
    start(1);
    value(&g_heads, 0);
    turns(1000);
    value(&g_signal, 1);
    turns(10000);
    check("headlights just off, the signal says night: never day", phones(1) && !g_days);
    start(0);
    value(&g_signal, 0);
    check("a first day by day: at once, nothing changes", phones(0) && !g_days);
    start(-1);
    ignition_is(0);
    value(&g_signal, 0);
    check("nothing known yet, a first day: at once, with the ignition off too", phones(0));
    /* the ignition off at night, by the headlights (0) and by the signal (1), its own message first or last */
    for (int source = 0; source < 2; ++source)
        for (int key_first = 0; key_first < 2; ++key_first) {
            start(1);
            if (source)
                value(&g_signal, 1);
            if (key_first) {
                ignition_is(0);
                turns(250);
            }
            value(&g_heads, 0);
            if (source)
                value(&g_signal, 0);
            if (!key_first) {
                turns(250);
                ignition_is(0);
            }
            turns(3600000);
            check("ignition off at night: night for as long as it is off", phones(1) && !g_days);
            value(&g_signal, 0);   /* the first one ever by the headlights */
            turns(3600000);
            check("... whatever arrives", phones(1) && !g_days);
            ignition_is(1);
            turns(1250);
            check("... on again, no lights yet: night", phones(1));
            value(&g_heads, 1);
            value(&g_signal, 1);
            turns(10000);
            check("... the lights are back: never day between", phones(1) && !g_days);
            value(&g_signal, 0);
            ignition_is(0);
            turns(3600000);
            ignition_is(1);
            turns(1750);
            check("... on again by day: night for 2 s", phones(1));
            turns(250);
            check("... then day", phones(0) && g_days == 1);
        }
    /* the rule alone */
    check("waits only with day after night", !nbt_day_night_waits(-1, 0, 0, 0, 0) && !nbt_day_night_waits(0, 1, 0, 0, 0) &&
          !nbt_day_night_waits(1, 2, 0, 0, 0) && !nbt_day_night_waits(1, -1, 0, 0, 0) && nbt_day_night_waits(12, 0, 0, 9999, 9999));
    check("both 2 s and the ignition", nbt_day_night_waits(1, 0, 1, 1999, 9999) && nbt_day_night_waits(1, 0, 1, 9999, 1999) &&
          nbt_day_night_waits(1, 0, 0, 2000, 2000) && !nbt_day_night_waits(1, 0, 1, 2000, 2000));
}

/* a car that never gives the signal: what nightPoll wrote before it, at every turn */
static void as_before(void)
{
    int old_lights = -1, old_night = -1, same = 1, seen = 0;
    long long old_ms = 0;
    unsigned seed = 4711;
    start(-1);
    for (int k = 0; k < 20000; ++k) {
        seed = seed * 1103515245u + 12345u;
        const int what = (int)(seed >> 16) % 12;
        if (what < 4) {
            old_lights = what - 1;
            old_ms = g_now;
            value(&g_heads, old_lights);
        } else if (what < 6) {
            ignition_is(what == 4);
        } else {
            turns(250);
        }
        if (old_lights != old_night && !(old_night > 0 && !old_lights && (!g_ignition || g_now - old_ms < 2000 || g_now - g_key_ms < 2000)))
            old_night = old_lights;
        same = same && old_night == g_night;
        seen |= 1 << (g_night + 1);
    }
    check("without the signal: as before, turn by turn", same && seen == 15);
}

static void texts(void)
{
    static const struct { const char* s; int is; } signals[] = {
        {"1\n", 0}, {"2\n", 1}, {"1", 0}, {"2", 1}, {"", -1}, {0, -1}, {"0\n", -1}, {"3\n", -1}, {"12\n", -1}, {"21\n", -1},
        {" 2\n", -1}, {"2 \n", -1}, {"-1\n", -1}, {"night\n", -1}, {"\n", -1}};
    for (size_t i = 0; i < sizeof(signals) / sizeof(signals[0]); ++i)
        check("the signal's text", nbt_day_night_signal(signals[i].s) == signals[i].is);
}

int main(void)
{
    chain();
    waits();
    as_before();
    texts();
    snprintf(g_scheme, sizeof(g_scheme), "/tmp/day_night_%d_scheme", (int)getpid());
    snprintf(g_lights, sizeof(g_lights), "/tmp/day_night_%d_lights", (int)getpid());
    static char long_day[200], key_cut[120], digit_cut[120], digit_last[120];
    memset(long_day, 'x', sizeof(long_day) - 1);
    memcpy(long_day, "day", 3);
    /* the key across byte 95 (only 95 bytes are read), its digit just past it, its digit the last byte read */
    memset(key_cut, ' ', sizeof(key_cut) - 1);
    memcpy(key_cut + 88, "\"headlights\":1", 14);
    memset(digit_cut, ' ', sizeof(digit_cut) - 1);
    memcpy(digit_cut + 82, "\"headlights\":1", 14);
    memset(digit_last, ' ', sizeof(digit_last) - 1);
    memcpy(digit_last + 81, "\"headlights\":1", 14);
    const struct text schemes[] = {
        {"", FILE_NONE}, {"", FILE_DIR}, {"", 0}, {"night", -1}, {"night\n", -1}, {"nightly", -1}, {"day", -1},
        {"day\n", -1}, {"daylight", -1}, {"Day", -1}, {"NIGHT", -1}, {"nigh", -1}, {"da", -1}, {"auto", -1},
        {" night", -1}, {"\n", -1}, {long_day, -1}, {"\0night", 6}, {"day\0", 4}, {"automatic\n", -1},
        {"auto-sensor\n", -1}, {"auto-parking\n", -1},   /* words of test versions: Automatic */
    };
    const struct text lights[] = {
        {"", FILE_NONE}, {"", FILE_DIR}, {"", 0}, {"{\"headlights\":0}", -1}, {"{\"headlights\":1}", -1},
        {"{\"headlights\":12}", -1}, {"{\"headlights\":00}", -1}, {"{\"headlights\":07}", -1},
        {"{\"headlights\":-1}", -1}, {"{\"headlights\": 1}", -1}, {"{\"headlights\":}", -1},
        {"{\"headlights\":x}", -1}, {"{}", -1}, {"headlights:1", -1}, {"\"headlights\":0\n", -1},
        {"{\"other\":1,\"headlights\":2}", -1}, {"\0{\"headlights\":1}", 17}, {"{\"headlights\":0", -1},
        {key_cut, -1}, {digit_cut, -1}, {digit_last, -1}, {"{\"headlights\":0}{\"headlights\":1}", -1},
        {"{\"headlights\":0}\n", -1}, {"{\"headlights\":1}\n", -1}, {"{\"headlights\":-1}\n", -1},   /* nightPoll's */
    };
    const int ns = (int)(sizeof(schemes) / sizeof(schemes[0])), nl = (int)(sizeof(lights) / sizeof(lights[0]));
    for (int i = 0; i < ns; ++i)
        for (int j = 0; j < nl; ++j) {
            char what[64];
            snprintf(what, sizeof(what), "scheme %d, headlights %d", i, j);
            compare(schemes[i].s, text_len(&schemes[i]), lights[j].s, text_len(&lights[j]), what);
        }
    /* the classes reach all three answers */
    const int all_three = g_answers[0] && g_answers[1] && g_answers[2];

    /* random pairs: pieces of the words and the key, digits, signs, spaces, NULs; lengths up to past the buffer */
    static const char* const pieces[] = {"night", "day", "\"headlights\":", "0", "1", "9", "-", " ", "\n", "{", "}",
                                         "x", "\"", ":", "\0", "n", "d", "headlights"};
    const int np = (int)(sizeof(pieces) / sizeof(pieces[0]));
    unsigned seed = 12345;
    for (int k = 0; k < 20000; ++k) {
        char s[160], h[160];
        int sl = 0, hl = 0;
        for (int side = 0; side < 2; ++side) {
            char* const out = side ? h : s;
            int len = 0;
            seed = seed * 1103515245u + 12345u;
            const int parts = (int)(seed >> 16) % 14;
            for (int p = 0; p < parts; ++p) {
                seed = seed * 1103515245u + 12345u;
                const int which = (int)(seed >> 16) % np;
                const int pl = which == 14 ? 1 : (int)strlen(pieces[which]);
                if (len + pl > (int)sizeof(s))
                    break;
                memcpy(out + len, pieces[which], (size_t)pl);
                len += pl;
            }
            seed = seed * 1103515245u + 12345u;
            const int kind = (int)(seed >> 16) % 16;   /* now and then no file, or a folder */
            if (side)
                hl = kind == 0 ? FILE_NONE : kind == 1 ? FILE_DIR : len;
            else
                sl = kind == 0 ? FILE_NONE : kind == 1 ? FILE_DIR : len;
        }
        char what[32];
        snprintf(what, sizeof(what), "random pair %d", k);
        compare(s, sl, h, hl, what);
    }
    put(g_scheme, "", FILE_NONE);
    put(g_lights, "", FILE_NONE);

    /* the rule on text alone: the scheme first, the headlights only when it says neither */
    ++g_n;
    const int pure = nbt_day_night("night", "{\"headlights\":0}") == 1 && nbt_day_night("day", "{\"headlights\":1}") == 0 &&
                     nbt_day_night(0, "{\"headlights\":1}") == 1 && nbt_day_night("auto", "{\"headlights\":0}") == 0 &&
                     nbt_day_night(0, 0) == -1 && nbt_day_night("", "") == -1 && nbt_day_night("auto", 0) == -1;
    if (!pure) {
        ++g_bad;
        printf("FAIL the rule on text alone\n");
    }
    /* the files are the session's: the plugin's nightPoll writes nbt-aa-night, which stays at night when the ignition
     * takes the lights with it; nbt-aa-headlights is the lights themselves, not the phones' day or night */
    ++g_n;
    if (strcmp(NBT_DAY_NIGHT_HEADLIGHTS, "/fs/ram3/nbt-aa-night") ||
        strcmp(NBT_DAY_NIGHT_SCHEME, "/var/opt/hmi/data/rw/NbtAndroidAutoRT/color-scheme")) {
        ++g_bad;
        printf("FAIL the files are not the session's\n");
    }
    ++g_n;
    if (!all_three) {
        ++g_bad;
        printf("FAIL the classes do not reach day, night and unknown\n");
    }
    printf("day_night: %d checks, %d failed (answers over the classes and pairs: unknown %d, day %d, night %d)\n", g_n,
           g_bad, g_answers[0], g_answers[1], g_answers[2]);
    return g_bad ? 1 : 0;
}
