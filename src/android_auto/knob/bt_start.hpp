// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Valentin Radu
//
// bt_start.hpp - when the driver's phone gets its Bluetooth back at the car's start. A drive that ended during CarPlay
// (Maintain Bluetooth off) leaves the phone's selection at 00 in the car, nothing ticked, so iDrive does not connect it
// by itself at the next start; nbt_knob sets it again and connects the phone. That waited 1 min, for the bridge board's
// CarPlay to come first (car 2026-12-04: the iPhone refused the board's iAP2 while the car's Bluetooth had it). Local
// wireless needs the opposite: CarPlay comes over the car's own Bluetooth, and nbt_carplay says so (kBtWait). Car
// 2026-12-15: the selection set at 78.7 s, the phone connected at 88.6 s, while nbt_carplay had been waiting for it.
// Pure, host-tested (test_bt_start_host.cpp).
#pragma once

namespace btstart {

const long long kHoldMs = 60000;      // the bridge board's CarPlay first (Maintain Bluetooth off)
const long long kFirstMs = 10000;     // nbt_carplay waits since then, at a start: the car may be connecting it itself
const long long kRoundMs = 15000;     // ... after a session, and from round to round
const long long kReclaimEveryMs = 20000;   // min gap between Bluetooth-audio reclaim cycles for EBUSY /dev/IAP1
const long long kReclaimDelayMs = 2000;    // pause between BTDDisconnectAs(3) ack and BTDConnectAs(3)
const int kReclaimMaxTries = 3;            // max reclaim cycles per wait before giving up

// the start's wait is over: its time, or nbt_carplay waits for the phone and the Bluetooth unit has been heard (it
// answers about 40 s after the start; a request before that is lost)
inline bool holdOver(long long now, long long until, bool waits, bool unitHeard) { return now >= until || (waits && unitHeard); }
// the start's give-back once its wait is over: a phone that is the car's telephone leaves everything as it is, unless
// nbt_carplay waits for the iPhone on the car's Bluetooth: that phone may be another's (owner 2026-12-21, a friend's
// phone connected first and CarPlay came on neither), so the driver's selection is set again
inline bool leaveAsItIs(bool connected, bool waits) { return connected && !waits; }
// from the moment nbt_carplay waits to the first connect
inline long long firstRound(bool sessionEnded) { return sessionEnded ? kRoundMs : kFirstMs; }
// from the selection set to the connect: the car's own connecting first, unless nbt_carplay waits for it
inline long long connectAfter(bool waits) { return waits ? 1000 : 5000; }
// /dev/IAP1 is held busy by io-fs-media while nbt_carplay waits: cycle Bluetooth audio (profile 3) once rate-limited
inline bool shouldReclaimIap(long long now, long long nextMs, int tries, bool busy, bool idle) {
    return busy && idle && tries < kReclaimMaxTries && now >= nextMs;
}
// /fs/ram3/nbt-aa-step says "ready" once the first picture has arrived (both CarPlay and Android Auto)
inline bool stepIsReady(const char* line) {
    return line && line[0] == 'r' && line[1] == 'e' && line[2] == 'a' && line[3] == 'd' && line[4] == 'y' &&
           (line[5] == '\0' || line[5] == '\n' || line[5] == '\r');
}

// Wireless Android Auto's calls (2026-12-26, a Galaxy S24): after a restart of the NBT the phone sometimes connects to the
// car's Bluetooth for its audio only, not as a telephone, and a call then plays on the phone. So during the session
// the car is asked whether a phone is its telephone, and if none is, to connect the session's own phone.
const long long kCallFirstMs = 10000;   // from the phone's session to the first look: the car's own connecting first
const long long kCallEveryMs = 15000;   // from a request to the look at what came of it, and from look to look
const long long kCallAnswerMs = 2000;   // for the car's answer
const int kCallMaxTries = 5;            // requests per session
const int kCallMaxSilent = 12;          // looks without an answer (the units answer late after a start): 3 min
enum CallStep {
    kCallWait,        // nothing to do now
    kCallAsk,         // ask the car whether a phone is its telephone
    kCallSend,        // none is: one connect request
    kCallConnected,   // a phone is (whichever it is, it stays): over
    kCallFailed,      // none after the last request: over
    kCallSilent       // no answer, so nothing is sent: again later, or over (CallLink.over)
};
struct CallLink {
    long long next, askedMs;   // the next step; when the car was asked (0: it is not)
    int tries, silent;
    bool over;
};
inline void callStart(CallLink& c, long long now) {
    c.next = now + kCallFirstMs;
    c.askedMs = 0;
    c.tries = c.silent = 0;
    c.over = false;
}
// each pass of a wireless session's loop. busy: a call or another Bluetooth request; known / connected: the car's answer
// since kCallAsk. A request goes out only on an answer from just now that no phone is the telephone.
inline CallStep callStep(CallLink& c, long long now, bool busy, bool known, bool connected) {
    if (c.over || now < c.next) return kCallWait;
    if (busy) { c.askedMs = 0; return kCallWait; }   // what was answered before it does not count after it
    if (!c.askedMs) { c.askedMs = now; return kCallAsk; }
    if (connected) { c.over = true; return kCallConnected; }
    if (!known && now - c.askedMs < kCallAnswerMs) return kCallWait;
    c.askedMs = 0;
    c.next = now + kCallEveryMs;
    if (!known) { c.over = ++c.silent >= kCallMaxSilent; return kCallSilent; }
    if (c.tries >= kCallMaxTries) { c.over = true; return kCallFailed; }
    ++c.tries;
    return kCallSend;
}

}   // namespace btstart
