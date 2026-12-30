// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
//
// wheel_speed.hpp - the car's speed as the wheels give it, listened to on the MOST bus (nothing is sent), for Android
// Auto's CAR_SPEED (aa_car.h). FBlock 05 instance 00, op Status: 621 speed (2 bytes, big endian, 1/64 km/h, FFFF
// invalid, about twice a second while driving), 626 direction (1 forward, 2 reverse, others say nothing), CB5 parking brake
// (1 released, 2 on, others say nothing; only when it changes) for PARKING_BRAKE. From NBT-AAD's
// car/vehicle.hpp, measured in its cars (NBT Evo). On this NBT 626 is there (motion_feed.hpp); 621 and CB5 are not
// confirmed in a car yet: without 621 aa_car.h takes iDrive's own speed, without CB5 the phone gets no parking brake. Pure, host-tested (test_wheel_speed_host.cpp).
#ifndef NBT_WHEEL_SPEED_HPP
#define NBT_WHEEL_SPEED_HPP

#include <stddef.h>
#include <stdint.h>

namespace wheelspeed {

enum { kCopyMs = 100 };   // one message comes once per receiver, about 1 ms apart

struct Feed {
    long long ms;         // when the last speed came, 0 = none yet
    long mmS;             // negative in reverse
    bool reverse, fresh;  // fresh: not taken by the main loop yet
    int brake;            // the parking brake: 0 not said yet, 1 released, 2 on
};

inline void take(Feed& f, uint16_t fkt, const uint8_t* d, size_t len, long long now) {
    if (fkt == 0x626 && len >= 1) {
        if (d[0] == 1 || d[0] == 2) f.reverse = d[0] == 2;
    } else if (fkt == 0xCB5 && len >= 1) {
        if (d[0] == 1 || d[0] == 2) f.brake = d[0];
    } else if (fkt == 0x621 && len == 2 && !(f.ms && now - f.ms < kCopyMs)) {
        const long raw = d[0] << 8 | d[1];
        if (raw == 0xFFFF) return;
        f.mmS = raw * 625 / 144;   // 1000 / (64 x 3.6)
        if (f.reverse) f.mmS = -f.mmS;
        f.ms = now;
        f.fresh = true;
    }
}

}   // namespace wheelspeed

#endif
