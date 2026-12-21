#pragma once
#include <stdint.h>

// Plain 6WA palette indices (21B). The cluster applies its day/night theme.
static const struct {
    uint8_t main, speed, speedOver, limitRing, limitDigits, units, street, eta, music;
    uint8_t arrow, laneTake, laneOther, laneBackground, compassRing, cutout;
    uint8_t bmwLimitDigits, bmwLimitDisc;
} kwa6Palette = {
    0x04, // main
    0x04, // speed
    0x0b, // speedOver
    0x0b, // limitRing
    0x04, // limitDigits
    0x04, // units
    0x02, // street
    0x02, // eta
    0x02, // music
    0x04, // arrow
    0x04, // laneTake
    0x08, // laneOther (including dividers)
    0x03, // laneBackground
    0x04, // compassRing
    0x0a, // cutout
    0x0a, // bmwLimitDigits
    0x04, // bmwLimitDisc
};
