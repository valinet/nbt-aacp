// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 the NBT Android Auto contributors
//
// song_list.hpp - the songs in the instrument cluster's track list: the title with its place in the queue ("Title 5/25").
// No car code in here; test_song_list_host.cpp runs it on a PC. The lists themselves: nbt_knob.cpp (kl), kombi_list.hpp.
#pragma once
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string>
#include <vector>
#include "cluster_scene.hpp"
#include "kombi_list.hpp"

namespace songs {

// the third line of nbt-cp-nowplaying / nbt-aa-nowplaying: "queue index (0-based, -1 not known) queue count"
struct Place { int index, count; };
inline Place place(const std::string& line) {
    Place p = { -1, 0 };
    if (sscanf(line.c_str(), "%d %d", &p.index, &p.count) != 2 || p.index < 0 || p.count < 1 || p.index >= p.count) {
        p.index = -1;
        p.count = 0;
    }
    return p;
}

// the title with its place, in the characters a row of the cluster has (kombi::kMaxChars; more is cut off there): a long
// title is shortened with an ellipsis, so that the place is always whole. The title alone for a queue of one, a place
// that is not known, and one that would take more than kPlaceMax characters ("12345/67890": too little title left).
enum { kPlaceMax = 10 };
inline std::string withPlace(const std::string& title, const Place& p) {
    char b[32];
    if (p.index < 0 || p.count < 2) return title;
    const int n = snprintf(b, sizeof(b), " %d/%d", p.index + 1, p.count);
    std::vector<uint8_t> u;
    if (n > kPlaceMax || title.empty()) return title;
    kombi::putText(u, title, (size_t)-1);   // as the cluster gets it: without what it cannot show
    const size_t have = u.size() / 2, room = (size_t)(kombi::kMaxChars - n);
    if (!have) return title;
    std::string out;
    size_t keep = have <= room ? have : room - 1;
    while (have > room && keep && u[2 * keep - 2] == 0 && u[2 * keep - 1] == ' ') --keep;   // no space before the ellipsis
    for (size_t i = 0; i < keep; ++i) cscene::utf8(out, (unsigned)(u[2 * i] << 8 | u[2 * i + 1]));
    return out + (have > room ? "\xe2\x80\xa6" : "") + b;
}

}  // namespace songs
