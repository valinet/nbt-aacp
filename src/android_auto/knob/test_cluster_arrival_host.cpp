// Host test of cluster_arrival.hpp: the arrival time and distance for the cluster's on-board computer (cluster-arrival).
//   - the distance as iDrive's navigation rounds it: 100 below 10 000, 1 000 from there, metres or 1/1000 mile;
//   - the arrival minute: the cluster's clock + the phone's seconds, both aged, floored, past midnight from 0;
//   - the 9 bytes of a route and of "no route", and the MOST message around them;
//   - the check before sending refuses every wrong field;
//   - the phone's values only in range: metres 0 to 20 000 km, seconds 0 to under a week (as nav.state has them);
//   - when a message goes out: on a change, 2 s apart, once more after the car's network was away, the no-route form
//     once, nothing for iDrive's navigation, and nothing at all with the option off.
//   g++ -std=gnu++0x -Wall -Wextra -I. -Iref test_cluster_arrival_host.cpp -o /tmp/tca && /tmp/tca
#include "cluster_arrival.hpp"
#include "most/msg.hpp"
#include <stdio.h>
#include <string>
#include <vector>

static int g_fail = 0, g_n = 0;
static void check(const char* what, bool ok) { ++g_n; if (!ok) { ++g_fail; printf("FAIL %s\n", what); } }
static void checkN(const char* what, long long got, long long want) {
    ++g_n;
    if (got != want) { ++g_fail; printf("FAIL %s: got %lld, want %lld\n", what, got, want); }
}
static std::string hex(const uint8_t* p, size_t n) {
    std::string s;
    char b[4];
    for (size_t i = 0; i < n; ++i) { snprintf(b, sizeof(b), i ? " %02x" : "%02x", p[i]); s += b; }
    return s;
}
static void checkHex(const char* what, const uint8_t* p, size_t n, const char* want) {
    ++g_n;
    if (hex(p, n) != want) { ++g_fail; printf("FAIL %s\n  got  %s\n  want %s\n", what, hex(p, n).c_str(), want); }
}

static void testDistance() {
    static const long long metric[][2] = { {0, 0}, {49, 0}, {50, 100}, {149, 100}, {150, 200}, {9949, 9900},
                                           {9950, 10000}, {9999, 10000}, {10000, 10000}, {10499, 10000},
                                           {10500, 11000}, {123456, 123000}, {20000000, 20000000} };
    for (size_t i = 0; i < sizeof(metric) / sizeof(metric[0]); ++i) {
        char w[64]; snprintf(w, sizeof(w), "metric %lld m", metric[i][0]);
        checkN(w, carrival::distance(metric[i][0], 2), metric[i][1]);
    }
    // 1/1000 mile: 1609 m = 999.8 -> 1000; 16 000 m = 9941.9 -> 9900; 16 093 m = 9999.8 -> 10000 (the border);
    // 100 km = 62137 -> 62000
    static const long long miles[][2] = { {1609, 1000}, {16000, 9900}, {16093, 10000}, {100000, 62000} };
    for (size_t i = 0; i < sizeof(miles) / sizeof(miles[0]); ++i) {
        char w[64]; snprintf(w, sizeof(w), "miles %lld m", miles[i][0]);
        checkN(w, carrival::distance(miles[i][0], 3), miles[i][1]);
        checkN(w, carrival::distance(miles[i][0], 4), miles[i][1]);
    }
}

static void testMinute() {
    checkN("10:00:00 + 0", carrival::minuteOfDay(10, 0, 0, 0, 0, 0), 600);
    checkN("10:00:59 + 0: the seconds dropped", carrival::minuteOfDay(10, 0, 59, 0, 0, 0), 600);
    checkN("10:00:59 + 1 s: the next minute", carrival::minuteOfDay(10, 0, 59, 0, 1, 0), 601);
    checkN("10:00:00 + 59 s", carrival::minuteOfDay(10, 0, 0, 0, 59, 0), 600);
    checkN("10:00:00 + 60 s", carrival::minuteOfDay(10, 0, 0, 0, 60, 0), 601);
    checkN("08:15:40 + 1234 s = 08:36:14", carrival::minuteOfDay(8, 15, 40, 0, 1234, 0), 8 * 60 + 36);
    checkN("23:59:59 + 0", carrival::minuteOfDay(23, 59, 59, 0, 0, 0), 1439);
    checkN("23:59:59 + 1 s: midnight", carrival::minuteOfDay(23, 59, 59, 0, 1, 0), 0);
    checkN("23:30:00 + 1 h", carrival::minuteOfDay(23, 30, 0, 0, 3600, 0), 30);
    checkN("10:00 + two days", carrival::minuteOfDay(10, 0, 0, 0, 2 * 86400, 0), 600);
    checkN("the clock read 45 s ago", carrival::minuteOfDay(10, 0, 30, 45000, 0, 0), 601);
    checkN("the phone's 120 s said 30 s ago", carrival::minuteOfDay(10, 0, 0, 0, 120, 30000), 601);
    checkN("the phone's 10 s said 20 s ago: no less than now", carrival::minuteOfDay(10, 0, 0, 0, 10, 20000), 600);
    checkN("both aged", carrival::minuteOfDay(10, 0, 50, 5000, 100, 5000), 602);   // 10:00:55 + 95 s = 10:02:30
}

static void testBytes() {
    uint8_t p[carrival::kLen];
    check("route", carrival::route(12345, 2, 11 * 60 + 25, p));
    checkHex("route 12 345 m 11:25", p, carrival::kLen, "00 00 2e e0 02 0b 19 00 02");
    check("route 7 km in miles", carrival::route(7000, 4, 0, p));
    checkHex("route 7 km = 4350 / 1000 mile, to 4400, 00:00", p, carrival::kLen, "00 00 11 30 04 00 00 00 02");
    check("route: no unit 1", !carrival::route(100, 1, 0, p));
    check("route: no minute 1440", !carrival::route(100, 2, 1440, p));
    check("route: no distance over 20 000 km", !carrival::route(20000001, 2, 0, p));
    check("route: no negative distance", !carrival::route(-1, 2, 0, p));
    carrival::noRoute(3, p);
    checkHex("no route", p, carrival::kLen, "ff ff ff ff 03 fd fd 00 00");
    checkN("unit: metres", carrival::unitFor(1, 0), 2);
    checkN("unit: km", carrival::unitFor(3, 4), 2);
    checkN("unit: feet = US", carrival::unitFor(6, 0), 4);
    checkN("unit: yards = GB", carrival::unitFor(7, 0), 3);
    checkN("unit: miles after yards", carrival::unitFor(4, 3), 3);
    checkN("unit: miles alone", carrival::unitFor(5, 0), 4);
    checkN("unit: miles after km", carrival::unitFor(4, 2), 4);
    checkN("unit: none yet", carrival::unitFor(0, 0), 2);
    checkN("unit: none keeps", carrival::unitFor(0, 3), 3);
    checkN("unit: unknown keeps", carrival::unitFor(-1, 4), 4);
}

static void testGate() {
    uint8_t p[carrival::kLen];
    carrival::route(12345, 2, 600, p);
    nbt::most::Msg good;
    carrival::fill(good, 0x0101, p);
    check("the built message passes", carrival::gate(good, 0x0101) == 0);
    checkHex("its payload", &good.data[0], good.data.size(), "00 00 2e e0 02 0a 00 00 02");
    uint8_t q[carrival::kLen];
    carrival::noRoute(2, q);
    nbt::most::Msg clear;
    carrival::fill(clear, 0x0101, q);
    check("the no-route message passes", carrival::gate(clear, 0x0101) == 0);
    nbt::most::Msg m;
    #define REFUSED(field, edit) do { m = good; edit; const char* r = carrival::gate(m, 0x0101); \
        ++g_n; if (!r || strcmp(r, field)) { ++g_fail; printf("FAIL refused %s: got %s\n", field, r ? r : "(passed)"); } } while (0)
    REFUSED("dst", m.dst = 0x0102);
    REFUSED("src", m.src = 0x0180);
    REFUSED("FBlock / instance", m.fblock = 0x53);
    REFUSED("FBlock / instance", m.inst = 1);
    REFUSED("function", m.fkt = 0x467);
    REFUSED("op", m.opType = 6);
    REFUSED("transmission", m.txType = 4);
    REFUSED("transmission", m.varTag = 2);
    REFUSED("transmission", m.varVal = 1);
    REFUSED("header tag", m.hdrTag = 33);
    REFUSED("length", m.data.resize(8));
    REFUSED("length", m.data.push_back(0));
    REFUSED("unit", m.data[4] = 1);
    REFUSED("unit", m.data[4] = 5);
    REFUSED("distance", (m.data[0] = 0x01, m.data[1] = 0x31, m.data[2] = 0x2d, m.data[3] = 0x01));   // 20 000 001
    REFUSED("hour", m.data[5] = 24);
    REFUSED("minute", m.data[6] = 60);
    REFUSED("am/pm", m.data[7] = 1);
    REFUSED("day", m.data[8] = 1);
    REFUSED("no-route form", (m.data[0] = m.data[1] = m.data[2] = m.data[3] = 0xff));
    good = clear;
    REFUSED("no-route form", m.data[5] = 0xfc);
    REFUSED("no-route form", m.data[7] = 1);
    REFUSED("no-route form", m.data[8] = 2);
    #undef REFUSED
    check("no cluster address: refused", carrival::gate(clear, 0) != 0);
    m = clear; m.data[8] = 0;
    check("day 0 passes", carrival::gate(m, 0x0101) == 0);
    carrival::route(20000000, 2, 0, p);
    carrival::fill(m, 0x0101, p);
    check("20 000 km passes", carrival::gate(m, 0x0101) == 0);
}

static carrival::Input input() {
    carrival::Input in;
    in.on = true; in.bmw = false; in.guiding = true;
    in.destM = 12345; in.etaS = 600; in.destAgeMs = 0; in.unit = 2;
    in.clock = true; in.h = 10; in.m = 0; in.s = 0; in.clockAgeMs = 0;
    return in;
}

static void testPacing() {
    uint8_t out[carrival::kLen];
    // option off, nothing shown: nothing built, nothing sent, however the rest looks
    {
        carrival::State st;
        carrival::Input in = input();
        in.on = false;
        memset(out, 0xAA, sizeof(out));
        checkN("off: nothing", carrival::step(in, st, 1000, out), carrival::kNothing);
        checkHex("off: nothing built", out, carrival::kLen, "aa aa aa aa aa aa aa aa aa");
        in.guiding = false;
        checkN("off, no guidance: nothing", carrival::step(in, st, 9000, out), carrival::kNothing);
        check("off: nothing shown", !st.shown && st.lastMs < 0);
        check("off: nothing at the end", !carrival::clearAtEnd(st, false, out));
    }
    // a route: sent, unchanged = nothing, changed = sent but 2 s apart
    carrival::State st;
    carrival::Input in = input();
    long long t = 10000;
    checkN("first", carrival::step(in, st, t, out), carrival::kRoute);
    checkHex("first's bytes (10:10)", out, carrival::kLen, "00 00 2e e0 02 0a 0a 00 02");
    carrival::sent(st, carrival::kRoute, out, t);
    checkN("unchanged", carrival::step(in, st, t + 5000, out), carrival::kNothing);
    in.destM = 12000;   // 12 000 again after rounding
    checkN("unchanged after rounding", carrival::step(in, st, t + 5000, out), carrival::kNothing);
    in.destM = 11400;   // 11 000
    checkN("changed within 2 s: waits", carrival::step(in, st, t + 1999, out), carrival::kNothing);
    checkN("changed after 2 s", carrival::step(in, st, t + 2000, out), carrival::kRoute);
    carrival::sent(st, carrival::kRoute, out, t + 2000);
    t += 2000;
    in.s = 0; in.clockAgeMs = 60000;   // the minute moves on (the reading aged by a minute)
    checkN("the minute moves", carrival::step(in, st, t + 2000, out), carrival::kRoute);
    checkHex("10:11", out, carrival::kLen, "00 00 2a f8 02 0a 0b 00 02");
    carrival::sent(st, carrival::kRoute, out, t + 2000);
    t += 2000;
    // the clock: none or too old = held (the row keeps what it has, nothing sent, no clear)
    in.destM = 9000;
    in.clock = false;
    checkN("no clock: held", carrival::step(in, st, t + 3000, out), carrival::kNothing);
    in.clock = true; in.clockAgeMs = carrival::kClockMaxAgeMs + 1;
    checkN("an old clock: held", carrival::step(in, st, t + 3000, out), carrival::kNothing);
    in.clockAgeMs = 100;
    check("held: still shown", st.shown);
    // the guidance ends: the no-route form once, 2 s after the last message, in the last route's unit
    in.guiding = false;
    checkN("ended within 2 s: waits", carrival::step(in, st, t + 1000, out), carrival::kNothing);
    checkN("ended: no-route form", carrival::step(in, st, t + 2000, out), carrival::kClear);
    checkHex("its bytes", out, carrival::kLen, "ff ff ff ff 02 fd fd 00 00");
    carrival::sent(st, carrival::kClear, out, t + 2000);
    checkN("once", carrival::step(in, st, t + 10000, out), carrival::kNothing);
    check("not shown after it", !st.shown);
    check("nothing at the end then", !carrival::clearAtEnd(st, false, out));
    // the destination's values too old (the phone stopped sending them): no-route form
    {
        carrival::State s2; carrival::Input i2 = input();
        checkN("route again", carrival::step(i2, s2, 0, out), carrival::kRoute);
        carrival::sent(s2, carrival::kRoute, out, 0);
        i2.destAgeMs = carrival::kDestMaxAgeMs + 1;
        checkN("old destination: cleared", carrival::step(i2, s2, 130000, out), carrival::kClear);
        i2 = input(); i2.destM = -1;
        carrival::State s3;
        checkN("no destination, nothing shown: nothing", carrival::step(i2, s3, 0, out), carrival::kNothing);
    }
    // iDrive's navigation draws: nothing, and never a clear of its values afterwards
    {
        carrival::State s2; carrival::Input i2 = input();
        carrival::step(i2, s2, 0, out);
        carrival::sent(s2, carrival::kRoute, out, 0);
        i2.bmw = true;
        checkN("iDrive draws: nothing", carrival::step(i2, s2, 5000, out), carrival::kNothing);
        check("iDrive draws: ours not shown", !s2.shown);
        i2.bmw = false; i2.guiding = false;
        checkN("after iDrive, no guidance: no clear", carrival::step(i2, s2, 30000, out), carrival::kNothing);
        i2.guiding = true;
        checkN("after iDrive, the phone guides: sent again", carrival::step(i2, s2, 30000, out), carrival::kRoute);
        carrival::sent(s2, carrival::kRoute, out, 30000);
        check("at the end while iDrive draws: no clear", !carrival::clearAtEnd(s2, true, out));
        check("at the end: the no-route form", carrival::clearAtEnd(s2, false, out));
        checkHex("its bytes", out, carrival::kLen, "ff ff ff ff 02 fd fd 00 00");
    }
    // the option switched off while ours is shown: the no-route form once, then nothing
    {
        carrival::State s2; carrival::Input i2 = input();
        i2.unit = 4;
        carrival::step(i2, s2, 0, out);
        carrival::sent(s2, carrival::kRoute, out, 0);
        i2.on = false;
        checkN("switched off: no-route form", carrival::step(i2, s2, 2000, out), carrival::kClear);
        checkHex("in the route's unit", out, carrival::kLen, "ff ff ff ff 04 fd fd 00 00");
        carrival::sent(s2, carrival::kClear, out, 2000);
        checkN("switched off: then nothing", carrival::step(i2, s2, 9000, out), carrival::kNothing);
    }
    // the car's network was away: the same route once more, 2 s apart as always, then only on a change again
    {
        carrival::State s2; carrival::Input i2 = input();
        i2.unit = 3;
        carrival::step(i2, s2, 0, out);
        carrival::sent(s2, carrival::kRoute, out, 0);
        const std::string first = hex(out, carrival::kLen);
        s2.again = true;
        checkN("network back within 2 s: waits", carrival::step(i2, s2, 1999, out), carrival::kNothing);
        i2.clock = false;
        checkN("network back, no clock yet: waits", carrival::step(i2, s2, 3000, out), carrival::kNothing);
        i2.clock = true;
        checkN("network back: the same route again", carrival::step(i2, s2, 3000, out), carrival::kRoute);
        checkHex("the same bytes", out, carrival::kLen, first.c_str());
        carrival::sent(s2, carrival::kRoute, out, 3000);
        checkN("network back: once", carrival::step(i2, s2, 9000, out), carrival::kNothing);
        s2.again = true;   // the guidance ends before the route went out again
        i2.guiding = false;
        checkN("network back, guidance over: no-route form", carrival::step(i2, s2, 9000, out), carrival::kClear);
        checkHex("in the route's unit", out, carrival::kLen, "ff ff ff ff 03 fd fd 00 00");
        carrival::sent(s2, carrival::kClear, out, 9000);
        checkN("and nothing after it", carrival::step(i2, s2, 20000, out), carrival::kNothing);
        carrival::State s3; carrival::Input i3 = input();
        s3.again = true; i3.on = false;
        checkN("network back, option off: nothing", carrival::step(i3, s3, 0, out), carrival::kNothing);
    }
    // refused by the check: nothing more
    {
        carrival::State s2; carrival::Input i2 = input();
        s2.off = true;
        checkN("refused: nothing", carrival::step(i2, s2, 0, out), carrival::kNothing);
        s2.shown = true;
        check("refused: nothing at the end", !carrival::clearAtEnd(s2, false, out));
    }
}

// the phone's values as nav.state has them (eta_sec, dest_m): only in range they make a route, else none is shown
static void testRanges() {
    uint8_t out[carrival::kLen];
    static const struct { long long m, s; bool route; const char* what; } k[] = {
        {0, 0, true, "0 m, 0 s"},
        {carrival::kMaxDist, 600, true, "20 000 km"},
        {carrival::kMaxDist + 1, 600, false, "over 20 000 km"},
        {-1, 600, false, "metres -1 (none)"},
        {(long long)0xFFFFFFFF80000000ULL, 600, false, "metres: the smallest int32 as the phone encodes it"},
        {12345, carrival::kMaxEtaS - 1, true, "a week less a second"},
        {12345, carrival::kMaxEtaS, false, "a week"},
        {12345, -1, false, "seconds -1 (none, or int32 -1 as the phone encodes it)"},
        {12345, (long long)0x7FFFFFFFFFFFFFFFULL, false, "seconds: the largest"},
    };
    for (size_t i = 0; i < sizeof(k) / sizeof(k[0]); ++i) {
        carrival::State st;
        carrival::Input in = input();
        in.destM = k[i].m; in.etaS = k[i].s;
        checkN(k[i].what, carrival::step(in, st, 0, out), k[i].route ? carrival::kRoute : carrival::kNothing);
    }
    // shown, then seconds out of range: the no-route form, as for none
    carrival::State st;
    carrival::Input in = input();
    carrival::sent(st, carrival::step(in, st, 0, out), out, 0);
    in.etaS = carrival::kMaxEtaS;
    checkN("shown, then a week: cleared", carrival::step(in, st, 2000, out), carrival::kClear);
}

int main() {
    testDistance();
    testMinute();
    testBytes();
    testGate();
    testRanges();
    testPacing();
    printf("%s: %d checks, %d failed\n", g_fail ? "FAIL" : "OK", g_n, g_fail);
    return g_fail ? 1 : 0;
}
