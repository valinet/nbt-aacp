#include <cassert>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <sys/stat.h>

#include "wa6_idle.hpp"
#include "wa6_palette.hpp"
#include "wa6_trip.hpp"

namespace {
int checks;
void check(bool ok) {
    assert(ok);
    ++checks;
}
}

int main() {
    check(kwa6Palette.main == 0x04);
    check(kwa6Palette.speed == 0x04 && kwa6Palette.speedOver == 0x0b);
    check(kwa6Palette.limitRing == 0x0b && kwa6Palette.limitDigits == 0x04);
    check(kwa6Palette.units == 0x04 && kwa6Palette.compassRing == 0x04);
    check(kwa6Palette.street == 0x02 && kwa6Palette.eta == 0x02 && kwa6Palette.music == 0x02);
    check(kwa6Palette.arrow == 0x04 && kwa6Palette.laneTake == 0x04);
    check(kwa6Palette.laneOther == 0x08 && kwa6Palette.laneBackground == 0x03);
    check(kwa6Palette.cutout == 0x0a && kwa6Palette.bmwLimitDigits == 0x0a && kwa6Palette.bmwLimitDisc == 0x04);

    for (int sector=0; sector<8; ++sector) {
        wa6Compass compass;
        check(compass.update(0, 2999, sector*45000000) == -1);
        check(compass.update(0, 3000, sector*45000000) == sector);
        check(compass.update(3000, 2999, -1) == sector);
    }
    wa6Compass compass;
    check(compass.update(0, 3000, 350000000) == 0);
    check(compass.update(1999, 3000, 90000000) == 0);
    check(compass.update(2000, 3000, 334000000) == 0);
    check(compass.update(2100, 3000, 26000000) == 0);
    check(compass.update(2200, 3000, 28000000) == 1);
    check(compass.update(5600, 3000, 18000000) == 1);
    check(compass.update(5700, 3000, 16000000) == 0);
    check(compass.update(8000, 3000, 360000000) == 0);
    check(compass.update(9000, 3000, 360000001) == -1);
    check(compass.update(10000, -1, 0) == -1);

    wa6Compass eastWest;
    check(eastWest.update(0, 3000, 90000000) == 2);
    check(eastWest.update(2000, 2999, 270000000) == 2);
    check(eastWest.update(2100, 3000, 270000000) == 6);
    check(eastWest.update(4100, 3000, -1) == -1);
    check(eastWest.update(4200, 2999, 90000000) == -1);
    check(eastWest.update(4300, 3000, 90000000) == 2);

    using namespace wa6trip;
    const int limits[] = {25, 35, 40, 65};
    const int thresholds[] = {30, 40, 50, 75};
    for (int i=0; i<4; ++i) {
        const double below = (thresholds[i]-1) * kKmhPerMph;
        const double edge = thresholds[i] * kKmhPerMph;
        SpeedWarning warning;
        check(!warning.update(0, below, limits[i], false));
        check(!warning.update(2000, below, limits[i], false));
        check(!warning.update(2200, edge, limits[i], false));
        check(!warning.update(4199, edge, limits[i], false));
        check(warning.update(4200, edge, limits[i], false));
        check(warning.update(4300, below, limits[i], false));
        check(warning.update(6299, below, limits[i], false));
        check(!warning.update(6300, below, limits[i], false));
    }
    const double metricLow = 55 + 5*kKmhPerMph;
    const double metricHigh = 60 + 10*kKmhPerMph;
    check(!isOverLimit(metricLow-.01, 55, true) && isOverLimit(metricLow, 55, true));
    check(!isOverLimit(metricHigh-.01, 60, true) && isOverLimit(metricHigh, 60, true));
    // nbt_cluster passes the shown number back as km/h (shown / (1/kKmhPerMph))
    check(isOverLimit(40 / (1 / kKmhPerMph), 35, false) && !isOverLimit(39 / (1 / kKmhPerMph), 35, false));
    check(isOverLimit(50 / (1 / kKmhPerMph), 40, false) && !isOverLimit(49 / (1 / kKmhPerMph), 40, false));

    SpeedWarning warning;
    check(!warning.update(0, 75*kKmhPerMph, 65, false));
    check(!warning.update(1000, 74*kKmhPerMph, 65, false));
    check(!warning.update(2000, 75*kKmhPerMph, 65, false));
    check(!warning.update(3000, 75*kKmhPerMph, 60, false));
    check(!warning.update(4999, 75*kKmhPerMph, 60, false));
    check(warning.update(5000, 75*kKmhPerMph, 60, false));
    check(!warning.update(5100, -1, 60, false));

    FILE* trip = tmpfile();
    check(trip != 0);
    fputs("driving.speedActual {\"speedActual\":71.5}\n"
          "driving.speedDisplayed {\"speedDisplayed\":75.5}\n"
          "driving.speedDisplayed_ms 1000\n"
          "sensors.fuel {\"fuel\":{\"range\":550}}\n"
          "engine.temperature {\"temperature\":{\"engine\":68,\"oil\":-4}}\n", trip);
    rewind(trip);
    const Sample sample = parse(trip);
    fclose(trip);
    check(sample.actual == 71.5);
    check(sample.range == 550 && sample.oil == -4);
    printf("6WA display: %d checks passed\n", checks);
}
