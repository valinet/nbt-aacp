// Host test of mute_pause.hpp: the radio's power button and a phone that reports its state some time after a key.
//   g++ -Wall -Wextra -Isrc/android_auto/knob src/android_auto/knob/test_mute_pause_host.cpp -o /tmp/tmp && /tmp/tmp
#include "mute_pause.hpp"
#include <stdio.h>
#include <string>

static int g_fail = 0, g_n = 0;
static void check(const std::string& what, bool ok) { ++g_n; if (!ok) { ++g_fail; printf("FAIL %s\n", what.c_str()); } }

struct Car {
    mutep::State s;
    mutep::Now n;
    int phone, lag, deaf;        // what it does, how late it says so, how many explicit keys it does not take
    long long reportAt;
    std::string keys;
    Car(bool carplay, int lagMs) : phone(2), lag(lagMs), deaf(0), reportAt(0) {
        n.ms = 100000; n.session = n.ours = true; n.call = false; n.carplay = carplay; n.media = 2;
    }
    void does(int state) { if (state != phone) { phone = state; reportAt = n.ms + lag; } }
    void pass(int ms) {
        for (const long long end = n.ms + ms; n.ms < end; n.ms += 20) {
            if (n.media != phone && n.ms >= reportAt) n.media = phone;
            const mutep::Act a = mutep::step(s, n);
            if (a == mutep::kNone) continue;
            keys += a == mutep::kPause ? "P" : a == mutep::kPlay ? "Y" : "T";
            if (a != mutep::kToggle && deaf) { --deaf; continue; }
            does(a == mutep::kPause ? 3 : a == mutep::kPlay ? 2 : 5 - phone);
        }
    }
    void off() { mutep::muted(s, n); }
    void on() { mutep::unmuted(s, n); }
};

int main() {
    for (int cp = 0; cp < 2; ++cp) for (int lag = 0; lag <= 1200; lag += 200) {
        char w[60];
        snprintf(w, sizeof(w), "%s, state %d ms late: ", cp ? "CarPlay" : "Android Auto", lag);
        const std::string at = w;
        { Car c(cp, lag); c.off(); c.pass(5000); check(at + "muted: paused by one key", c.phone == 3 && c.keys.size() == 1);
          c.on(); c.pass(5000); check(at + "back: plays by one key", c.phone == 2 && c.keys.size() == 2);
          check(at + "nothing left to do", c.s.idle()); }
        { Car c(cp, lag); c.does(3); c.pass(2000); c.off(); c.pass(3000); c.on(); c.pass(3000);
          check(at + "paused before: no key", c.keys.empty() && c.phone == 3); }
        // the button pressed 2 to 5 times, 60 to 2000 ms apart: the phone ends as the sound does
        for (int presses = 2; presses <= 5; ++presses) for (int gap = 60; gap <= 2000; gap += 97) {
            Car c(cp, lag);
            for (int i = 0; i < presses; ++i) { if (i & 1) c.on(); else c.off(); c.pass(gap); }
            c.pass(6000);
            snprintf(w, sizeof(w), "%d presses, %d ms apart", presses, gap);
            check(at + w, c.phone == (presses & 1 ? 3 : 2));
        }
        { Car c(cp, lag); c.off(); c.pass(4000); c.does(2); c.pass(4000); c.keys.clear(); c.on(); c.pass(4000);
          check(at + "started by the driver while muted: no key", c.keys.empty() && c.phone == 2); }
        { Car c(cp, lag); c.off(); c.pass(3000); check(at + "source left: ours to resume", mutep::left(c.s));
          c.n.ours = false; c.keys.clear(); c.on(); c.pass(4000); check(at + "... no key on the other source", c.keys.empty()); }
        { Car c(cp, lag); c.off(); c.pass(3000); c.on(); c.pass(100); check(at + "sound back, then left: ours", mutep::left(c.s)); }
        { Car c(cp, lag); c.off(); check(at + "left before the pause went out: not ours", !mutep::left(c.s)); }
        { Car c(cp, lag); c.off(); c.pass(3000); c.n.call = true; c.on(); c.keys.clear(); c.pass(9000);
          check(at + "a call: not during it", c.keys.empty()); c.n.call = false; c.pass(4000);
          check(at + "... after it", c.phone == 2 && c.keys.size() == 1); }
        { Car c(cp, lag); c.n.call = true; c.off(); c.pass(3000); check(at + "muted in a call: no key", c.keys.empty()); }
        { Car c(cp, lag); c.off(); c.pass(3000); c.n.session = false; c.pass(100); check(at + "session over: forgotten", c.s.idle()); }
    }
    { Car c(true, 400); c.deaf = 1; c.off(); c.pass(6000); check("CarPlay, pause not taken: one play / pause", c.keys == "PT" && c.phone == 3); }
    { Car c(true, 400); c.off(); c.pass(3000); c.deaf = 1; c.on(); c.pass(6000); check("CarPlay, play not taken: one play / pause", c.keys == "PYT" && c.phone == 2); }
    { Car c(true, 0); c.n.media = 0; c.phone = 0; c.off(); c.pass(3000); check("state not known: no key", c.keys.empty()); }
    printf("%s: %d/%d\n", g_fail ? "FAIL" : "PASS", g_n - g_fail, g_n);
    return g_fail ? 1 : 0;
}
