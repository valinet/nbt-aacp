// Host test of the patched Android Auto core (patches/nbt-aad-*.patch) on Linux: a phone on a socket pair, no encryption
// (a stand-in for aa_cryptor.hpp). Car sensors, the Bluetooth pairing answer, fragments both ways, the silence limit.
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// <core>: milestone-7 as scripts/build_all.py prepares it (add_nbt_aad), without its src/aa_cryptor.*
//   g++ -std=gnu++0x -pthread -Isrc/android_auto/test_stub -I<core>/src -I<core>/include
//       src/android_auto/test_session_car_host.cpp <core>/src/{aa_session,sdr_builder,crash_handler}.cpp
//       <core>/src/audio/audio_acks.cpp -o /tmp/tsc && /tmp/tsc
#define private public   // sendChannelMessage: no message is long enough yet
#include "aa_session.hpp"
#undef private
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

typedef std::vector<uint8_t> Bytes;
static int g_fail = 0, g_n = 0;
static void check(const char* what, bool ok) { ++g_n; if (!ok) ++g_fail; fprintf(stderr, "%s %s\n", ok ? "ok  " : "FAIL", what); }
static double now() { timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }

struct Frame { int ch, flags; uint32_t total; Bytes d; };
static bool get(int fd, uint8_t* p, size_t n, int ms) {
    while (n) {
        pollfd q = {fd, POLLIN, 0};
        if (poll(&q, 1, ms) <= 0) return false;
        const ssize_t k = read(fd, p, n);
        if (k <= 0) return false;
        p += k; n -= k;
    }
    return true;
}
static bool frame(int fd, Frame& f, int ms = 1000) {
    uint8_t h[4], t[4];
    if (!get(fd, h, 4, ms)) return false;
    f.ch = h[0]; f.flags = h[1]; f.total = 0;
    if ((h[1] & 3) == 1) { if (!get(fd, t, 4, ms)) return false; f.total = t[0] << 24 | t[1] << 16 | t[2] << 8 | t[3]; }
    f.d.resize(h[2] << 8 | h[3]);
    return get(fd, &f.d[0], f.d.size(), ms);
}
static void put(int fd, int ch, int flags, const Bytes& d, uint32_t total = 0) {
    Bytes w;
    w.push_back(ch); w.push_back(flags); w.push_back(d.size() >> 8); w.push_back(d.size());
    if ((flags & 3) == 1) for (int s = 24; s >= 0; s -= 8) w.push_back(total >> s);
    w.insert(w.end(), d.begin(), d.end());
    if (write(fd, &w[0], w.size()) != (ssize_t)w.size()) abort();
}
static Bytes hex(const char* s) { Bytes b; unsigned v; int k; while (sscanf(s, "%x%n", &v, &k) == 1) { b.push_back(v); s += k; } return b; }
static bool is(const Frame& f, int ch, const char* h) { return f.ch == ch && f.d == hex(h); }
static bool has(const Bytes& d, const Bytes& x) {
    for (size_t i = 0; i + x.size() <= d.size(); ++i) if (Bytes(d.begin() + i, d.begin() + i + x.size()) == x) return true;
    return false;
}
// up to the service discovery response
static int begin(nbt::AASession& s, Frame& sdr) {
    int sv[2];
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv) || !s.start(sv[0])) abort();
    Frame f;
    frame(sv[1], f);
    put(sv[1], 0, 3, hex("0 2 0 1 0 7 0 0"));
    frame(sv[1], f);                              // ClientHello
    put(sv[1], 0, 3, hex("0 3 1 1"));
    while (frame(sv[1], f) && !(f.d[0] == 0 && f.d[1] == 4)) {}
    put(sv[1], 0, 0x0b, hex("0 5"));
    if (!frame(sv[1], sdr)) abort();
    return sv[1];
}

int main() {
    signal(SIGPIPE, SIG_IGN);
    const char* const log = "/tmp/test_session_car.log";   // what the core prints
    if (!freopen(log, "w", stdout)) return 1;
    setenv("NBT_SDR_IDENTITY", "1", 1);
    setenv("NBT_RX_TIMEOUT_S", "3", 1);
    setenv("NBT_CAR_GPS", "1", 1);
    Frame f, sdr;
    nbt::AASession s;
    int fd = begin(s, sdr);
    const Bytes three = hex("08 01 12 0c 0a 02 08 01 0a 02 08 0a 0a 02 08 0d");
    check("car GPS, nothing known: three sensors", sdr.d[1] == 6 && has(sdr.d, three));
    check("no address: no Bluetooth channel", !has(sdr.d, hex("08 0f 32")));
    put(fd, 1, 0x0b, hex("80 01 08 08"));
    check("gear started: acknowledged", frame(fd, f) && is(f, 1, "80 02 08 00"));
    check("nothing known: no event", !frame(fd, f, 200));
    s.postCarGear(nbt::AASession::kGearReverse);
    check("gear R", frame(fd, f) && is(f, 1, "80 03 42 02 08 66"));
    s.postCarGear(nbt::AASession::kGearReverse);
    check("the same gear: not again", !frame(fd, f, 200));
    s.postCarGear(nbt::AASession::kGearNeutral);
    check("gear N, a 0 is written", frame(fd, f) && is(f, 1, "80 03 42 02 08 00"));
    s.postCarSpeed(10000);
    s.postCarParkingBrake(true);
    check("speed and brake not started: nothing", !frame(fd, f, 200));
    put(fd, 1, 0x0b, hex("80 01 08 03"));
    check("speed started", frame(fd, f) && is(f, 1, "80 02 08 00") && frame(fd, f) && is(f, 1, "80 03 1a 03 08 90 4e"));
    s.postCarSpeed(0);
    check("speed 0", frame(fd, f) && is(f, 1, "80 03 1a 02 08 00"));
    s.postCarSpeed(-1);
    check("speed in reverse", frame(fd, f) && is(f, 1, "80 03 1a 0b 08 ff ff ff ff ff ff ff ff ff 01"));
    put(fd, 1, 0x0b, hex("80 01 08 07"));
    check("brake started: the newest", frame(fd, f) && is(f, 1, "80 02 08 00") && frame(fd, f) && is(f, 1, "80 03 3a 02 08 01"));

    // fragments from the phone: a ping answers what got through
    put(fd, 1, 0x08, hex("80 01 08 08"));                               // MIDDLE without FIRST
    put(fd, 1, 0x0a, hex("80 01 08 08"));                               // LAST without FIRST
    check("orphans dropped", !frame(fd, f, 200));
    put(fd, 1, 0x09, hex("80 01"), 4);
    put(fd, 1, 0x0a, hex("08 08"));
    check("FIRST + LAST", frame(fd, f) && is(f, 1, "80 02 08 00") && frame(fd, f) && is(f, 1, "80 03 42 02 08 00"));
    put(fd, 1, 0x09, hex("80 01"), 4);
    put(fd, 1, 0x0b, hex("80 01 08 08"));
    check("one frame in between", frame(fd, f) && is(f, 1, "80 02 08 00") && frame(fd, f));
    put(fd, 1, 0x0a, hex("08 08"));
    check("the rest of the unfinished one dropped", !frame(fd, f, 200));

    // fragments to the phone (the session thread waits meanwhile)
    Bytes big(40000);
    for (size_t i = 0; i < big.size(); ++i) big[i] = (uint8_t)(i * 7 >> 3);
    check("40000 bytes sent", s.sendChannelMessage(14, &big[0], big.size()));
    Bytes got;
    bool form = true;
    static const int want[3] = {0x09, 0x08, 0x0a};
    for (int i = 0; i < 3; ++i) {
        form = form && frame(fd, f) && f.ch == 14 && f.flags == want[i] && f.d.size() <= 16120 && (i || f.total == 40000);
        got.insert(got.end(), f.d.begin(), f.d.end());
    }
    check("FIRST, MIDDLE, LAST and the same bytes", form && got == big);
    s.sendChannelMessage(14, &big[0], 16120);
    check("16120 bytes: one frame", frame(fd, f) && f.flags == 0x0b && f.d.size() == 16120);

    // silence: with a wake every 100 ms the 3 s still end it, and pings keep it
    for (int i = 0; i < 40; ++i) {
        if (i % 10 == 0) put(fd, 0, 3, hex("0 b 8 1"));
        s.postCarSpeed(5000 + i);
        usleep(100000);
    }
    check("pings: 4 s with wakes, still there", s.isActive());
    const double t0 = now();
    while (s.isActive() && now() - t0 < 8) { s.postCarSpeed(5000); usleep(100000); }
    const double took = now() - t0;
    fprintf(stderr, "     ended after %.1f s of silence\n", took);
    check("silent: ended after the limit although woken", took > 1.5 && took < 4.5);
    s.stop();
    close(fd);

    // the next session: the values stay, the starts do not; with the Bluetooth address
    setenv("NBT_BT_ADDR", "AA:BB:CC:DD:EE:FF", 1);
    fd = begin(s, sdr);
    check("known now: six sensors", has(sdr.d, hex("08 01 12 18 0a 02 08 01 0a 02 08 03 0a 02 08 07 0a 02 08 08 0a 02 08 0a 0a 02 08 0d")));
    check("the Bluetooth channel", has(sdr.d, hex("08 0f 32 13 0a 11 41 41 3a 42 42")));
    s.postCarGear(nbt::AASession::kGearPark);
    check("not started in this session", !frame(fd, f, 200));
    put(fd, 15, 0x0b, hex("80 01 0a 11 31 32 3a 33 34 3a 35 36 3a 37 38 3a 39 41 3a 42 43 10 02"));   // 12:34:56:78:9A:BC
    check("pairing request answered", frame(fd, f) && is(f, 15, "80 02 08 00 10 01"));
    s.stop();
    close(fd);
    fflush(stdout);
    std::string said;
    if (FILE* l = fopen(log, "r")) {
        char b[4096];
        for (size_t k; (k = fread(b, 1, sizeof(b), l)) > 0;) said.append(b, k);
        fclose(l);
    }
    remove(log);
    check("the log has the messages' first bytes", said.find("Data: 80 01 08 08") != std::string::npos);
    check("... not the pairing request's: the phone's address", said.find("BluetoothPairingRequest") != std::string::npos &&
              said.find("80 01 0A 11") == std::string::npos && said.find("31 32 3A 33") == std::string::npos &&
              said.find("12:34") == std::string::npos);
    check("... nor the car's", said.find("AA:BB") == std::string::npos && said.find("41 41 3A 42") == std::string::npos);
    fprintf(stderr, "%d checks, %d failed\n", g_n, g_fail);
    return g_fail != 0;
}
