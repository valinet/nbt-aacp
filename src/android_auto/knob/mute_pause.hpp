// mute_pause.hpp - the radio's power button (the volume knob's push) pauses the phone's music, as it does BMW's own.
//
// The button mutes the car: the connection "No Audio" (008) beside our source, or the volume 0 right after 15/0C C04; the
// source stays ours, so the phone played on into the mute and an audiobook ran away. Muted, the phone is paused if it played; with the sound back
// (the button again, or the volume turned) it plays again, only if that pause was ours: music the driver had paused
// stays paused.
//   - The phone's state (2 playing, 3 paused) comes some tenths of a second after a key, so for kSettleMs after our own
//     key it is not believed.
//   - CarPlay has a play and a pause of its own; if the state says after kRetryMs that one was not taken, the play /
//     pause key follows, once. Android Auto has only the play / pause key: it waits until the state can be believed.
//   - The play waits kBackMs: choosing another source unmutes too, and a phone that starts then would take the source
//     back. If our source is left while muted, "back on our source" (onSource) plays it again.
// Pure logic: nbt_knob gives it the events (MOST thread) and calls step (main thread), both under one lock.
#pragma once

namespace mutep {

enum Act { kNone, kPause, kPlay, kToggle };   // the keys 127, 126, 85
enum { kPlaying = 2, kPaused = 3 };
enum { kSettleMs = 1500, kRetryMs = 2000, kBackMs = 300 };

struct Now {
    long long ms;
    bool session, ours, call, carplay;        // a session runs, our source is the main one, a call, CarPlay (or Android Auto)
    int media;                                // the phone's state
};

struct State {
    bool pauseDue, held, playDue;             // to pause / paused by us / to play again
    bool stopped, retried;                    // the pause was reported / the second try is done
    bool watch;                               // a CarPlay play whose effect is not reported yet
    long long pausedMs, playedMs, dueMs;
    State() : pauseDue(false), held(false), playDue(false), stopped(false), retried(false), watch(false),
              pausedMs(0), playedMs(0), dueMs(0) {}
    bool idle() const { return !pauseDue && !held && !watch; }
};

// the button muted the car; true: the phone is paused now or already was by us
inline bool muted(State& s, const Now& n) {
    if (s.playDue) { s.playDue = false; return true; }          // muted again before the play went out
    if (s.held || s.pauseDue) return true;
    if (!n.session || !n.ours || n.call) return false;
    const bool ourPlay = s.playedMs && n.ms - s.playedMs < kSettleMs;   // just started by us, not reported yet
    if (n.media != kPlaying && !ourPlay) return false;
    s.pauseDue = true;
    s.watch = false;
    return true;
}

// the sound is back, by a key of the driver's
inline void unmuted(State& s, const Now& n) {
    if (s.pauseDue) { s.pauseDue = false; return; }              // the pause never went out
    if (s.held && !s.playDue) { s.playDue = true; s.dueMs = n.ms + kBackMs; }
}

// our source is left; true: the phone is paused by us, so no other pause, and it plays again back on the source
inline bool left(State& s) {
    const bool held = s.held;
    s = State();
    return held;
}

inline Act step(State& s, const Now& n) {
    if (s.idle()) return kNone;
    if (!n.session) { s = State(); return kNone; }
    if (s.pauseDue) {
        s.pauseDue = false;
        if (!n.ours || n.call) return kNone;
        s.held = true;
        s.stopped = s.retried = false;
        s.pausedMs = n.ms;
        return n.carplay ? kPause : kToggle;
    }
    if (s.held) {
        const bool settled = n.ms - s.pausedMs >= kSettleMs;
        if (n.media != kPlaying) s.stopped = true;
        else if (!settled) s.stopped = false;
        else if (s.stopped) { s = State(); return kNone; }       // the driver started it again meanwhile
        if (s.playDue) {
            if (n.ms < s.dueMs || !n.ours || n.call || (!n.carplay && !settled)) return kNone;
            const bool stopped = s.stopped;
            s = State();
            if (!n.carplay && !stopped) return kNone;            // the pause was not taken: it still plays
            s.playedMs = n.ms;
            s.watch = n.carplay;
            return n.carplay ? kPlay : kToggle;
        }
        if (n.carplay && !s.stopped && !s.retried && n.ms - s.pausedMs >= kRetryMs) {
            s.retried = true;
            return kToggle;
        }
        return kNone;
    }
    if (n.media == kPlaying) { s.watch = false; return kNone; }
    if (n.ms - s.playedMs < kRetryMs) return kNone;
    s.watch = false;
    return n.media == kPaused && n.ours && !n.call ? kToggle : kNone;
}

}  // namespace mutep
