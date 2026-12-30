// Host test of bt_start.hpp: the driver's phone back on the car's Bluetooth at the start.
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Valentin Radu
//   g++ -Wall -Wextra -Isrc/android_auto/knob src/android_auto/knob/test_bt_start_host.cpp -o /tmp/tbs && /tmp/tbs
#include "bt_start.hpp"
#include <stdio.h>

static int g_fail = 0, g_n = 0;
static void check(const char* what, bool ok) { ++g_n; if (!ok) { ++g_fail; printf("FAIL %s\n", what); } }

// nbt_knob's start at 16.4 s, the unit heard at `heard`, nbt_carplay waiting from `waits` on (-1: never), both in ms:
// when the selection is set
static long long setAt(long long heard, long long waits) {
    for (long long t = 16400; t < 200000; t += 500)
        if (btstart::holdOver(t, 16400 + btstart::kHoldMs, waits >= 0 && t >= waits, t >= heard)) return t;
    return -1;
}

// A wireless Android Auto session from 0 ms on, a pass every 50 ms, the car's answer 100 ms after it is asked. A phone is
// the telephone from `connectedAt` on (-1 never), it is busy in [busyFrom, busyTo), the car answers from `answersAt` on.
struct Run { int asks, sends, silent; long long firstAsk, sendAt[8], endAt; btstart::CallStep end; bool sentBusy; };
static Run callRun(long long connectedAt, long long busyFrom, long long busyTo, long long answersAt, long long length = 400000) {
    btstart::CallLink c;
    btstart::callStart(c, 0);
    Run r = {0, 0, 0, -1, {0}, -1, btstart::kCallWait, false};
    long long asked = -1;
    for (long long t = 0; t < length; t += 50) {
        const bool busy = t >= busyFrom && t < busyTo;
        const bool known = asked >= 0 && t >= asked + 100 && t >= answersAt;
        const btstart::CallStep s = btstart::callStep(c, t, busy, known, known && connectedAt >= 0 && t >= connectedAt);
        if (s == btstart::kCallAsk) { asked = t; if (!r.asks++) r.firstAsk = t; }
        if (s == btstart::kCallSend) { if (r.sends < 8) r.sendAt[r.sends] = t; ++r.sends; r.sentBusy |= busy; }
        if (s == btstart::kCallSilent) ++r.silent;
        if (c.over && r.endAt < 0) { r.endAt = t; r.end = s; }
    }
    return r;
}

static void callTests() {
    Run r = callRun(0, 0, 0, 0);
    check("call link: a phone is the telephone: asked at 10 s, nothing sent, over",
          r.firstAsk == 10000 && r.asks == 1 && !r.sends && r.end == btstart::kCallConnected);
    r = callRun(-1, 0, 0, 0);
    check("call link: none ever: 5 requests, then over", r.sends == 5 && r.end == btstart::kCallFailed);
    bool apart = true;
    for (int i = 1; i < 5; ++i) apart = apart && r.sendAt[i] - r.sendAt[i - 1] >= 15000 && r.sendAt[i] - r.sendAt[i - 1] <= 15200;
    check("... the first after about 10 s, then about 15 s apart", r.sendAt[0] >= 10000 && r.sendAt[0] <= 10200 && apart);
    check("... each after an answer of its own, one more look after the last", r.asks == 6 && r.endAt - r.sendAt[4] >= 15000);
    r = callRun(12000, 0, 0, 0);
    check("call link: connected after the first request: no second", r.sends == 1 && r.end == btstart::kCallConnected);
    r = callRun(75000, 0, 0, 0);
    check("call link: connected after the fifth: seen", r.sends == 5 && r.end == btstart::kCallConnected);
    r = callRun(-1, 5000, 60000, 0);
    check("call link: a call: nothing asked or sent until it is over", r.firstAsk == 60000 && r.sends == 5 && !r.sentBusy);
    r = callRun(-1, 10050, 30000, 0);
    check("call link: busy between question and answer: asked again after it", r.asks == 7 && r.sendAt[0] > 30000 && !r.sentBusy);
    r = callRun(40000, 10050, 60000, 0);
    check("call link: another phone connected meanwhile: it stays", !r.sends && r.end == btstart::kCallConnected);
    r = callRun(-1, 0, 0, 1000000);
    check("call link: no answer: nothing sent, over after 12 looks", !r.sends && r.silent == 12 && r.end == btstart::kCallSilent);
    r = callRun(-1, 0, 0, 50000);
    check("call link: a late answer: the 5 requests from then on", r.sends == 5 && r.sendAt[0] >= 50000 && r.silent > 0);
    btstart::CallLink c;
    btstart::callStart(c, 0);
    btstart::callStep(c, 10000, false, false, false);
    check("call link: one instance says connected, the other nothing yet: over",
          btstart::callStep(c, 10050, false, false, true) == btstart::kCallConnected && c.over);
    btstart::callStart(c, 500000);
    check("call link: the next session starts anew", !c.over && !c.tries && c.next == 510000);
}

int main() {
    callTests();
    const long long car = setAt(39100, 46000);   // the car's start of 2026-12-15 (78.7 s then)
    check("local wireless: as soon as nbt_carplay waits", car >= 46000 && car <= 46500);
    check("the unit not heard yet: when it is", setAt(52000, 46000) >= 52000 && setAt(52000, 46000) <= 52500);
    check("the bridge board, the cable, no phone: the minute as before", setAt(39100, -1) == 76400);
    check("the unit never heard: the minute", setAt(1000000, 46000) == 76400);
    check("connected 1 s later, else the car first", btstart::connectAfter(true) == 1000 && btstart::connectAfter(false) == 5000);
    check("a start without a leftover: the car has 10 s", btstart::firstRound(false) == 10000);
    check("after a session as before", btstart::firstRound(true) == 15000);
    check("the start's give-back: a phone the car's telephone leaves it, as before", btstart::leaveAsItIs(true, false));
    check("... not while nbt_carplay waits: that phone may be a friend's (2026-12-21)", !btstart::leaveAsItIs(true, true));
    check("... no phone: given back", !btstart::leaveAsItIs(false, false) && !btstart::leaveAsItIs(false, true));
    check("reclaim: fires immediately when busy and idle", btstart::shouldReclaimIap(5000, 0, 0, true, true));
    check("reclaim: skipped when not busy", !btstart::shouldReclaimIap(5000, 0, 0, false, true));
    check("reclaim: skipped when BT command already running", !btstart::shouldReclaimIap(5000, 0, 0, true, false));
    check("reclaim: rate-limited within 20 s", !btstart::shouldReclaimIap(24999, 25000, 1, true, true));
    check("reclaim: allowed again at 20 s", btstart::shouldReclaimIap(25000, 25000, 1, true, true));
    check("reclaim: stops after 3 attempts", !btstart::shouldReclaimIap(100000, 25000, 3, true, true));
    check("stepIsReady: matches ready with newline", btstart::stepIsReady("ready\n") && btstart::stepIsReady("ready"));
    check("stepIsReady: rejects waiting stages", !btstart::stepIsReady("Wireless: Wi-Fi \"NBT-CarPlay\" ready\n"));
    check("stepIsReady: rejects empty or null", !btstart::stepIsReady("") && !btstart::stepIsReady(0));
    printf("%d checks, %d failed\n", g_n, g_fail);
    return g_fail != 0;
}
