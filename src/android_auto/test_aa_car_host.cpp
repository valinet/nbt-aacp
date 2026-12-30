// Host test of aa_car.h, the car's speed and gear for Android Auto.
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
//   g++ -Wall -Wextra -Isrc/android_auto src/android_auto/test_aa_car_host.cpp -o /tmp/tac && /tmp/tac
#include "aa_car.h"

static int g_fail = 0, g_n = 0;
static void check(const char* what, bool ok) { ++g_n; if (!ok) { ++g_fail; printf("FAIL %s\n", what); } }

int main() {
    check("gears", aa_car_gear("{\"gear\":1}\n") == 0 && aa_car_gear("{\"gear\":2}\n") == 102 &&
                       aa_car_gear("{\"gear\":3}\n") == 101 && aa_car_gear("{\"gear\":5}\n") == 100 &&
                       aa_car_gear("{\"gear\":12}\n") == 100);
    check("gears not known", aa_car_gear("{\"gear\":15}\n") == AA_CAR_GEAR_NONE && aa_car_gear("") == AA_CAR_GEAR_NONE &&
                                 aa_car_gear("{\"error\":400}") == AA_CAR_GEAR_NONE && aa_car_gear("{\"gear\":4}") == AA_CAR_GEAR_NONE);
    const char* t36 = "driving.averageSpeed {\"averageSpeed\":51.0}\ndriving.speedActual {\"speedActual\":36.0}\n";
    const char* t0 = "driving.speedActual {\"speedActual\":0}\n";
    check("iDrive's speed", aa_car_idrive_speed(t36) == 10000 && aa_car_idrive_speed(t0) == 0 &&
                                aa_car_idrive_speed("driving.speedActual {\"error\":400}\n") == -1 &&
                                aa_car_idrive_speed("{\"speedActual\":999}") == -1);
    aa_car c;
    aa_car_init(&c);
    long v = 7;
    check("nothing known", !aa_car_speed(&c, "", "", -1, 1000, &v));
    check("the wheels first", aa_car_speed(&c, "5000 9000\n", t36, 100, 6000, &v) && v == 9000);
    check("the wheels old: iDrive's", aa_car_speed(&c, "5000 9000\n", t36, 100, 7500, &v) && v == 10000);
    check("reverse by the gear", aa_car_speed(&c, "", t36, 102, 7600, &v) && v == -10000);
    check("iDrive's unchanged: 10 s", aa_car_speed(&c, "", t36, 100, 16000, &v) && !aa_car_speed(&c, "", t36, 100, 16001, &v));
    check("iDrive's 0 for good", aa_car_speed(&c, "", t0, 101, 20000, &v) && v == 0 && aa_car_speed(&c, "", t0, 101, 900000, &v));
    check("an old 0 of the wheels does not hide iDrive's", aa_car_speed(&c, "5000 0\n", t36, 100, 900000, &v) && v == 10000);
    aa_car_init(&c);
    check("only the wheels, standing: quiet", aa_car_speed(&c, "5000 0\n", "", 101, 900000, &v) && v == 0);
    check("only the wheels, driving: old", !aa_car_speed(&c, "5000 9000\n", "", 100, 900000, &v));
    check("a time ahead of now", !aa_car_speed(&c, "5000 9000\n", "", 100, 4000, &v));
    printf("%d checks, %d failed\n", g_n, g_fail);
    return g_fail != 0;
}
