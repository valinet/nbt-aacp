// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 the NBT Android Auto contributors
//
// Host test of song_list.hpp: the title with its place in the queue, the queue to choose from. All titles are made up.
//   g++ -std=gnu++0x -Wall -Wextra -I. test_song_list_host.cpp -o /tmp/ts && /tmp/ts
#include "song_list.hpp"
#include <stdio.h>

static int g_fail = 0, g_n = 0;

static void check(const char* what, bool ok) {
    ++g_n;
    if (ok) return;
    ++g_fail;
    printf("FAIL %s\n", what);
}
static void same(const char* what, const std::string& got, const std::string& want) {
    ++g_n;
    if (got == want) return;
    ++g_fail;
    printf("FAIL %s: \"%s\", want \"%s\"\n", what, got.c_str(), want.c_str());
}
// characters the cluster gets of it
static size_t shown(const std::string& s) {
    std::vector<uint8_t> v;
    kombi::putText(v, s);
    return v.size() / 2;
}
static std::string times(const char* s, int n) {
    std::string o;
    while (n-- > 0) o += s;
    return o;
}

static void places() {
    using songs::place;
    using songs::withPlace;
    same("a place", withPlace("Song", place("4 25")), "Song 5/25");
    same("the first of two", withPlace("Song", place("0 2")), "Song 1/2");
    same("the last", withPlace("Song", place("24 25")), "Song 25/25");
    same("a queue of one", withPlace("Song", place("0 1")), "Song");
    same("an empty queue", withPlace("Song", place("0 0")), "Song");
    same("not known (Android Auto)", withPlace("Song", place("-1 0")), "Song");
    same("no index, a count", withPlace("Song", place("-1 25")), "Song");
    same("an index past the end", withPlace("Song", place("25 25")), "Song");
    same("no third line", withPlace("Song", place("")), "Song");
    same("not numbers", withPlace("Song", place("x y")), "Song");
    same("5,000 songs", withPlace("Song", place("4999 5000")), "Song 5000/5000");
    same("a place too long for the row", withPlace("Song", place("12344 67890")), "Song");
    same("no title", withPlace("", place("4 25")), "");
    same("paused", withPlace("|| Song", place("4 25")), "|| Song 5/25");

    // 25 characters in a row: 20 for the title beside " 5/25"
    same("a title that just fits", withPlace("12345678901234567890", place("4 25")), "12345678901234567890 5/25");
    same("one more: shortened", withPlace("123456789012345678901", place("4 25")), "1234567890123456789\xe2\x80\xa6 5/25");
    same("no space before the ellipsis", withPlace("123456789012345678 abcdef", place("4 25")),
         "123456789012345678\xe2\x80\xa6 5/25");
    const std::string cyr = times("\xd0\x96", 60), jpn = times("\xe6\xad\x8c", 60);
    same("60 Cyrillic letters", withPlace(cyr, place("4 25")), times("\xd0\x96", 19) + "\xe2\x80\xa6 5/25");
    same("60 Japanese characters", withPlace(jpn, place("4 25")), times("\xe6\xad\x8c", 19) + "\xe2\x80\xa6 5/25");
    check("the row is full, not more", shown(withPlace(jpn, place("4 25"))) == 25);
    check("5,000 songs, long title: full, not more", shown(withPlace(cyr, place("4999 5000"))) == 25);
    // what the cluster leaves out does not count
    same("emoji", withPlace("\xf0\x9f\x94\xa5 Song \xf0\x9f\x94\xa5", place("4 25")), "Song 5/25");
    same("only emoji", withPlace("\xf0\x9f\x94\xa5", place("4 25")), "\xf0\x9f\x94\xa5");
    same("cut in the middle of a character", withPlace("Song \xe6\xad", place("4 25")), "Song 5/25");
    same("a very long title", withPlace(std::string(5000, 'a'), place("4 25")), std::string(19, 'a') + "\xe2\x80\xa6 5/25");
}

// nbt_carplay's file: list, first song, songs in the queue, titles
static std::string file(unsigned list, unsigned start, unsigned total, unsigned rows, const char* name = "Song") {
    char b[80];
    snprintf(b, sizeof(b), "%u %u %u %u\n", list, start, total, rows);
    std::string o = b;
    for (unsigned i = 0; i < rows; ++i) { snprintf(b, sizeof(b), "%s %u\n", name, start + i); o += b; }
    return o;
}

static void queues() {
    using namespace songs;
    Queue q, w;
    check("25 songs", parse(file(3, 0, 25, 25), q) && q.titles.size() == 25 && q.list == 3 && q.total == 25 && q.head == "3 0 25 25");
    same("the last row", row(q, 24), "Song 24");
    check("has", q.has(0) && q.has(24) && !q.has(25));
    check("one song", parse(file(1, 0, 1, 1), q) && q.has(0) && !q.has(1));
    check("none", !parse(file(1, 0, 0, 0), q) && q.titles.empty());
    check("nothing", !parse("", q));
    check("only a header", !parse("1 0 5 5\n", q) && q.titles.empty() && q.head.empty());
    check("cut off", !parse("1 0 2 2\nSong 0\nSong", q));
    check("more here than in the queue", !parse(file(1, 20, 25, 6), q));
    check("a first song past the end", !parse(file(1, 25, 25, 1), q));
    check("not numbers", !parse("Song\nSong\n", q));
    check("a queue without titles in it", parse("1 8 20 3\n\n\nLast\n", q));
    same("... shows its numbers", row(q, 8), "9");
    same("... and the title there is", row(q, 10), "Last");

    // 200 of 5,000, 30 at a time
    check("200 of 5,000", parse(file(7, 2400, 5000, 200), q));
    Page p = page(q, 2500, 30);
    check("around the focus", p.first == 2485 && p.rows == 30);
    p = page(q, 2400, 30);
    check("the beginning", p.first == 2400 && p.rows == 30);
    p = page(q, 2599, 30);
    check("the end", p.first == 2570 && p.rows == 30);
    bool ok = true;
    for (unsigned f = 2400; f < 2600; ++f) {
        p = page(q, f, 30);
        ok = ok && f >= p.first && f < p.first + p.rows && p.first >= 2400 && p.first + p.rows <= 2600;
    }
    check("every song can be reached", ok);
    parse(file(1, 0, 12, 12), w);
    p = page(w, 5, 30);
    check("a short queue whole", p.first == 0 && p.rows == 12);

    parse(file(8, 2450, 5000, 200), w);
    check("the list moved: the focus stays on its song", keepFocus(q, w, 2510, 2520) == 2510);
    check("the song is not in it any more: the one playing", keepFocus(q, w, 2410, 2520) == 2520);
    parse(file(9, 2400, 5000, 200, "Other"), w);
    check("another queue: the one playing", keepFocus(q, w, 2510, 2520) == 2520);
}

int main() {
    places();
    queues();
    printf("%d of %d checks passed\n", g_n - g_fail, g_n);
    return g_fail != 0;
}
