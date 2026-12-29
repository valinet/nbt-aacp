// Host test of daynight_ask.hpp: when nbt_knob asks the car for its day / night, and whom.
//   g++ -std=gnu++98 -Wall -Wextra src/android_auto/knob/test_daynight_ask_host.cpp -o /tmp/tda && /tmp/tda
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Valentin Radu
#include "daynight_ask.hpp"
#include <stdio.h>
#include <vector>

static int g_n = 0, g_fail = 0;
static void check(const char* what, bool ok) { ++g_n; if (!ok) { ++g_fail; printf("FAIL %s\n", what); } }

// nbt_knob's main loop, a turn every 20 ms
struct Run {
    dayask::Ask a;
    bool link, known, automatic;
    unsigned self, addr;
    long long now;
    std::vector<long long> sent, read, used;
    Run() : link(true), known(false), automatic(true), self(0x2032), addr(0x3002), now(100000) {}
    void go(long long ms) {
        for (const long long end = now + ms; now < end; now += 20) {
            const dayask::Step s = dayask::step(a, link, self, addr, known, now);
            if (s == dayask::kUsedUp) used.push_back(now);
            if (s != dayask::kReadScheme) continue;
            read.push_back(now);
            if (dayask::ask(a, automatic, now)) sent.push_back(now);
        }
    }
    bool apart(const std::vector<long long>& v, long long ms) const {
        for (size_t i = 1; i < v.size(); ++i) if (v[i] - v[i - 1] < ms) return false;
        return true;
    }
};

struct Reg {
    std::vector<uint8_t> b;
    explicit Reg(uint32_t n) { for (int i = 0; i < 4; ++i) b.push_back((uint8_t)(n >> (8 * i))); }
    Reg& add(unsigned addr, unsigned key) {
        b.push_back((uint8_t)addr); b.push_back((uint8_t)(addr >> 8)); b.push_back((uint8_t)key); b.push_back((uint8_t)(key >> 8));
        return *this;
    }
    unsigned find() const { return dayask::addressOf(&b[0], (uint32_t)b.size(), dayask::kKey); }
};

static void registry() {
    check("no payload", !dayask::addressOf(0, 0, dayask::kKey) && !dayask::addressOf(0, 100, dayask::kKey));
    const uint8_t few[] = {1, 0, 0, 0, 0x02, 0x30, 0x00, 0x05};
    bool none = true;
    for (uint32_t len = 0; len < sizeof(few); ++len) none = none && !dayask::addressOf(few, len, dayask::kKey);
    check("a short one, cut anywhere: none", none);
    check("whole: found", dayask::addressOf(few, sizeof(few), dayask::kKey) == 0x3002);
    check("empty list", !Reg(0).find() && !Reg(0).add(0x3002, 0x0500).find());
    check("other entries only", !Reg(3).add(0x3002, 0x0501).add(0x0500, 0x3002).add(0x3002, 0x0005).find());
    check("first", Reg(3).add(0x3002, 0x0500).add(0x3003, 0x0501).add(0x100E, 0x0300).find() == 0x3002);
    check("last", Reg(3).add(0x100E, 0x0300).add(0x3003, 0x0501).add(0x3002, 0x0500).find() == 0x3002);
    check("twice: the first", Reg(3).add(0x3002, 0x0500).add(0x100E, 0x0300).add(0x3003, 0x0500).find() == 0x3002);
    check("without an address: passed over", Reg(2).add(0, 0x0500).add(0x3002, 0x0500).find() == 0x3002);
    check("past the count: not an entry", !Reg(1).add(0x100E, 0x0300).add(0x3002, 0x0500).find());
    check("a count far too high: what is there", Reg(0xFFFFFFFFu).add(0x100E, 0x0300).add(0x3002, 0x0500).find() == 0x3002 &&
          !Reg(0x40000001u).add(0x100E, 0x0300).find());
    std::vector<uint8_t> junk(203, 0xFF);
    check("garbage", !dayask::addressOf(&junk[0], (uint32_t)junk.size(), dayask::kKey));
}

int main() {
    registry();
    {
        Run r;
        r.go(120000);
        check("no answer: three asks", r.sent.size() == 3);
        check("the first with the link up for 2 s", r.sent[0] - 100000 >= 2000 && r.sent[0] - 100000 < 2100);
        check("10 s apart", r.apart(r.sent, 10000) && r.sent[2] - r.sent[0] < 21000);
        check("used up: said once, 10 s after the last", r.used.size() == 1 && r.used[0] - r.sent[2] >= 10000);
        check("the choice not read any more", r.read.size() == 3);
        r.link = false; r.go(5000); r.link = true; r.go(120000);
        check("the link lost and back: still three in all", r.sent.size() == 3 && r.used.size() == 1 && r.read.size() == 3);
    }
    {
        Run r;
        r.go(5000);
        r.known = true;
        r.go(120000);
        check("answered: no other ask, nothing read, nothing said", r.sent.size() == 1 && r.read.size() == 1 && r.used.empty());
    }
    {
        Run r;
        r.go(23000);
        r.known = true;
        r.go(120000);
        check("the third answered: not used up", r.sent.size() == 3 && r.used.empty());
    }
    {
        Run r;
        r.known = true;
        r.go(120000);
        check("the car's value came by itself: never asked, never read", r.sent.empty() && r.read.empty() && r.used.empty());
    }
    {
        Run r;
        r.automatic = false;
        r.go(60000);
        check("Always Light or Always Dark: nothing sent, nothing said", r.sent.empty() && r.used.empty());
        check("the choice read every 2 s at most", r.read.size() > 1 && r.apart(r.read, 2000));
        const long long at = r.now;
        r.automatic = true;
        r.go(60000);
        check("Automatic picked later: the three asks then", r.sent.size() == 3 && r.sent[0] - at <= 2020 && r.apart(r.sent, 10000));
        check("and used up", r.used.size() == 1);
    }
    {
        Run r;
        r.go(3000);
        r.automatic = false;
        r.go(60000);
        check("picked away: no more", r.sent.size() == 1 && r.used.empty() && r.apart(r.read, 2000));
        r.automatic = true;
        r.go(60000);
        check("and back: the two left", r.sent.size() == 3 && r.used.size() == 1);
    }
    {
        Run r;
        r.link = false;
        r.go(60000);
        check("no link: nothing", r.sent.empty() && r.read.empty());
        const long long at = r.now;
        r.link = true;
        r.go(1900);
        check("not in its first 2 s", r.sent.empty());
        r.go(1000);
        check("then", r.sent.size() == 1 && r.sent[0] - at >= 2000);
    }
    {
        Run r;
        r.go(1900); r.link = false; r.go(100); r.link = true; r.go(1900);
        check("the link lost before: the 2 s again", r.sent.empty());
        r.go(200);
        check("then asked", r.sent.size() == 1);
    }
    {
        Run r;
        r.self = 0;
        r.go(60000);
        check("our own device not known: nothing", r.sent.empty() && r.read.empty());
        r.self = 0x2032; r.addr = 0;
        r.go(60000);
        check("no 05/00 in the registry: nothing", r.sent.empty() && r.read.empty() && r.used.empty());
        r.addr = 0x3002;
        r.go(100);
        check("the registry late: asked then", r.sent.size() == 1);
    }
    printf("%d checks, %d failed\n", g_n, g_fail);
    return g_fail != 0;
}
