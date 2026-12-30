// Host test of wheel_speed.hpp, the car's speed heard on the MOST bus.
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
//   g++ -Wall -Wextra -Isrc/android_auto/knob src/android_auto/knob/test_wheel_speed_host.cpp -o /tmp/tws && /tmp/tws
#include "wheel_speed.hpp"
#include <stdio.h>

static int g_fail = 0, g_n = 0;
static void check(const char* what, bool ok) { ++g_n; if (!ok) { ++g_fail; printf("FAIL %s\n", what); } }

int main() {
    wheelspeed::Feed f = {0, 0, false, false, 0};
    const uint8_t v36[2] = {0x09, 0x00}, v72[2] = {0x12, 0x00}, inv[2] = {0xFF, 0xFF}, zero[2] = {0, 0};
    const uint8_t fwd = 1, rev = 2, unclear = 3;
    check("nothing yet", !f.ms && !f.fresh);
    wheelspeed::take(f, 0x621, v36, 2, 1000);
    check("2304 = 36 km/h = 10 m/s", f.mmS == 10000 && f.ms == 1000 && f.fresh);
    wheelspeed::take(f, 0x621, v72, 2, 1001);
    check("within 100 ms: a copy", f.mmS == 10000 && f.ms == 1000);
    wheelspeed::take(f, 0x621, v72, 2, 1500);
    check("the next one", f.mmS == 20000 && f.ms == 1500);
    wheelspeed::take(f, 0x621, inv, 2, 2000);
    wheelspeed::take(f, 0x621, v36, 1, 2500);
    wheelspeed::take(f, 0x622, v36, 2, 2500);
    check("invalid, odd length, another function", f.mmS == 20000 && f.ms == 1500);
    wheelspeed::take(f, 0x626, &rev, 1, 2600);
    wheelspeed::take(f, 0x621, v36, 2, 3000);
    check("reverse", f.mmS == -10000);
    wheelspeed::take(f, 0x626, &unclear, 1, 3100);
    wheelspeed::take(f, 0x621, v36, 2, 3500);
    check("unclear: as before", f.mmS == -10000);
    wheelspeed::take(f, 0x626, &fwd, 1, 3600);
    wheelspeed::take(f, 0x621, zero, 2, 4000);
    check("standing", f.mmS == 0 && f.ms == 4000);
    wheelspeed::take(f, 0xCB5, &unclear, 1, 4100);
    check("parking brake not said", f.brake == 0);
    wheelspeed::take(f, 0xCB5, &rev, 1, 4200);
    check("parking brake on", f.brake == 2);
    wheelspeed::take(f, 0xCB5, &unclear, 1, 4300);
    check("a value that says nothing keeps it", f.brake == 2);
    wheelspeed::take(f, 0xCB5, &fwd, 1, 4400);
    check("parking brake released", f.brake == 1 && f.mmS == 0);
    printf("%d checks, %d failed\n", g_n, g_fail);
    return g_fail != 0;
}
