// daynight_ask.hpp - when nbt_knob asks the car for its own day / night (Display > Suggested Appearance >
// Automatic). Pure, host-tested (test_daynight_ask_host.cpp).
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Valentin Radu
//
// The car sends FBlock 05 instance 00 C31 only when it changes: until the first change after a start nothing is known and
// the headlights decide. So nbt_knob asks for it (a Get, nothing registered, nothing set) while no value has come: at most
// kAsks times in its run, kApartMs apart, the link up for kLinkMs, and only with Automatic chosen; picked later, the asks
// left are used then. CAR-INPUT(day-night-signal): one car (F10, 6WB cluster) answers the first Get; whether others do is not
// known. Without an answer all stays as it was.
#ifndef NBT_DAYNIGHT_ASK_HPP
#define NBT_DAYNIGHT_ASK_HPP
#include <stdint.h>

namespace dayask {

enum { kAsks = 3, kApartMs = 10000, kLinkMs = 2000, kSchemeMs = 2000 };
const uint16_t kKey = 0x0500;   // the registry's key: FBlock << 8 | instance

// the device with that key in the MOST server's registry (u32 count, then u16 address, u16 key, little endian), the first
// one; 0 none
inline unsigned addressOf(const uint8_t* p, uint32_t len, uint16_t key) {
    if (!p || len < 4) return 0;
    const uint32_t n = p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24, room = (len - 4) / 4;
    for (uint32_t i = 0; i < n && i < room; ++i) {
        const uint8_t* e = p + 4 + i * 4;
        const unsigned addr = e[0] | (unsigned)e[1] << 8;
        if ((e[2] | (unsigned)e[3] << 8) == key && addr) return addr;
    }
    return 0;
}

enum Step { kNothing, kReadScheme, kUsedUp };   // kReadScheme: read the choice now and give it to ask()
struct Ask {
    int asks;            // sent in this run
    bool up, told;       // told: kUsedUp was given
    long long upAt, readAt, nextAt;
    Ask() : asks(0), up(false), told(false), upAt(0), readAt(0), nextAt(0) {}
};

// every turn of the main loop. link: up; self, addr: our device's and the car's address, 0 not known; known: a valid value
// has come. kUsedUp comes once, kApartMs after the last ask
inline Step step(Ask& a, bool link, unsigned self, unsigned addr, bool known, long long now) {
    if (link && !a.up) a.upAt = now;
    a.up = link;
    if (known) return kNothing;
    if (a.asks >= kAsks) {
        if (a.told || now < a.nextAt) return kNothing;
        a.told = true;
        return kUsedUp;
    }
    if (!link || !self || !addr || now - a.upAt < kLinkMs || now < a.nextAt || now < a.readAt) return kNothing;
    a.readAt = now + kSchemeMs;
    return kReadScheme;
}
// after kReadScheme: automatic, that is the choice; true: send the Get now (counted, sent or not)
inline bool ask(Ask& a, bool automatic, long long now) {
    if (!automatic || a.asks >= kAsks) return false;
    ++a.asks;
    a.nextAt = now + kApartMs;
    return true;
}

}   // namespace dayask
#endif
