/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu. GNU GPL version 3 with the additional permission in NOTICE.md (GPLv3 parts). */
/* nbt_camera_side.h: when nbt_decoder hands its car stream back for BMW's cameras, and when it may set one up again
 * (nbt_decoder.c, docs/DECODER.md "Cameras and our stream"; host test test_camera_side_host.c).
 *
 * What is known (valinet/nbt-aacp discussion 120, JayJay3071/nbt-android-auto issues 168 and 174, car logs there):
 * - iDrive turns on the window server's frame watchdog for a camera's window ("setWatchdog ... window=1052 ...
 *   enabled=1"). While a stream of ours exists, even hidden, the camera's stream is not the driving stream
 *   ("drivingStream 0"), the watchdog counts errors ("checkWatchdog ... ERROR", WatchdogInfo::nextError) and the
 *   camera's picture goes black. Seen for the side cameras in the front bumper (F10 / F11, issue 168, discussion 120,
 *   and for the F34 in issue 204) and for the F15's rear camera in reverse (issue 174, 2013 F15 with Surround View);
 *   not seen for the rear camera of an F11 without it. So our stream goes when a side camera or night vision opens,
 *   before the parking display opens, and, with decoder.reverserelease, as reverse is engaged.
 * - Our stream closed, or a new one started, while another camera's stream is live (reverse, or the parking
 *   assistant with its rear camera / 360 view) stops the window server at WalServerInterface_NVIDIA.cpp(1526) and the
 *   head unit resets (discussion 120, car). So it never goes then, except in the gap between the two cameras' streams
 *   when a side camera opens over a live one: the first one's stream ends within 0.1 s, the side camera's starts 1 s
 *   later at the earliest (car: 1.0 and 9.4 s), so ours goes 400 to 550 ms after the opening, not in reverse.
 * - The 360 view (or any of the parking assistant's displays) opened from our picture, then the side cameras: with our
 *   stream there, iDrive's video application starts the side camera only when no other video stream exists at the
 *   moment the 360 view closes, so the side picture stayed off until the 360 view was opened again (discussion 120).
 *   So when iDrive is about to open its parking display, the plugin's hook asks for our stream first and opens the
 *   display only once it is gone (cam_side_park): no camera's stream has started yet, as iDrive has not been told.
 * - In reverse the rear camera's stream starts about half a second after the car says R (docs/DECODER.md "Reverse and
 *   the head unit reset"). By default our stream stays then, hidden, as it did (no reset seen that way on cars whose
 *   rear camera has no watchdog). With decoder.reverserelease (for cars such as the F15, issue 174) it goes in the
 *   first CAM_REVERSE_RELEASE_MS after R, and never later: closing it while the rear camera runs would reset the unit.
 * - After a live camera ended, no new stream for 700 ms (the parking camera's stream ends some 20 ms after
 *   PDCStatus 2). With the parking assistant still on by the car (PDCStatus 1 stays while the sensors are on, also with
 *   iDrive's parking screen left) iDrive can still run its camera behind our page: no new stream while it is, for at
 *   most CAM_LIVE_WAIT_MAX_MS of our page on screen (a PDCStatus 2 that never came, car 2026-12-13, pdc_state.hpp).
 */
#ifndef NBT_CAMERA_SIDE_H
#define NBT_CAMERA_SIDE_H

enum {
    CAM_GAP_FROM_MS = 400,          /* a side camera over a live camera: our stream goes this long after its opening */
    CAM_GAP_TO_MS = 550,            /* ... and no later (the side camera's stream may start after 1 s) */
    CAM_AFTER_LIVE_MS = 700,        /* no new stream this soon after a live camera ended */
    CAM_LIVE_WAIT_MAX_MS = 30000,   /* our page on screen this long with the parking assistant on: a new stream anyway */
    CAM_REVERSE_RELEASE_MS = 250,   /* decoder.reverserelease: our stream goes only this soon after R */
    CAM_PARK_OPEN_MAX_MS = 3000     /* after cam_side_park: the parking display has this long to show up */
};

enum { CAM_NOTHING, CAM_HAND_BACK, CAM_RELEASE, CAM_RELEASE_LATE };

struct cam_side {
    int hold;               /* no stream of ours: the phone's pictures are dropped until our page is back */
    int side;               /* a side camera or night vision is open (the plugin's /fs/ram3/nbt-aa-camera) */
    int live;               /* reverse, or the parking assistant on (car or plugin) */
    int escaped;            /* the wait for the parking assistant's off gave up (CAM_LIVE_WAIT_MAX_MS) */
    long long over_at;      /* the side camera opened over a live camera, at; 0: it did not */
    long long live_off_at;  /* the last live camera ended, at; 0: none yet */
    long long page_since;   /* our page on screen since; 0: it is not */
    long long park_at;      /* cam_side_park handed the stream back at, and the parking display has not shown up yet
                             * (our page still on screen, no camera live): no new stream meanwhile; 0: none */
};

/* a new stream must wait: a camera is live (unless the wait gave up), or one ended less than 700 ms ago */
static inline int cam_side_wait(const struct cam_side* s, long long now)
{
    if (s->live && !s->escaped)
        return 1;
    return s->live_off_at && now - s->live_off_at < CAM_AFTER_LIVE_MS;
}

/* the phone's picture is not decoded: no stream of ours now, a side camera is open, or none may be set up yet
 * (coming: reverse just engaged or a side camera, camera_coming's 2; the parking assistant is s->live) */
static inline int cam_side_drop(const struct cam_side* s, long long now, int ready, int coming)
{
    return s->hold || s->side || (!ready && (coming || cam_side_wait(s, now)));
}

/* every round of the read loop (20 ms). side: the camera file exists; live: reverse or the parking assistant (gear 2,
 * the plugin's PDC 1, or the car's PDCStatus 1); reverse: gear 2; ready: our stream exists; page: our page is on screen
 * (no /fs/ram3/nbt-aa-hidden). What the decoder does now: hand the stream back, or our page is back without it (the
 * next key frame sets up a new one; late: the wait for the parking assistant's off gave up) */
static inline int cam_side_step(struct cam_side* s, long long now, int side, int live, int reverse, int ready, int page)
{
    if (side && !s->side && !s->hold && ready && live)
        s->over_at = now;
    s->side = side;
    if (!side)
        s->over_at = 0;
    if (live)
        s->live_off_at = 0;
    else if (s->live)
        s->live_off_at = now;
    s->live = live;
    if (!live)
        s->escaped = 0;
    if (!page)
        s->page_since = 0;
    else if (!s->page_since)
        s->page_since = now;
    /* the parking display asked for showed up (our page left, or its camera live), or never came */
    if (s->park_at && (!page || live || now - s->park_at >= CAM_PARK_OPEN_MAX_MS))
        s->park_at = 0;
    if (!s->hold && side) {
        const long long since = now - s->over_at;
        const int may = s->over_at ? since >= CAM_GAP_FROM_MS && since <= CAM_GAP_TO_MS && !reverse : !live;
        if (may || !ready) {
            s->hold = 1;
            return ready ? CAM_HAND_BACK : CAM_NOTHING;
        }
        return CAM_NOTHING;
    }
    if (s->hold && !side && page && !s->park_at) {
        if (!cam_side_wait(s, now)) {
            s->hold = 0;
            return CAM_RELEASE;
        }
        if (s->live && !reverse && now - s->page_since >= CAM_LIVE_WAIT_MAX_MS) {
            s->escaped = 1;
            s->hold = 0;
            return CAM_RELEASE_LATE;
        }
    }
    return CAM_NOTHING;
}

/* iDrive is about to open its parking display (the plugin asks, before it lets iDrive go on): our stream goes now if no
 * camera is live but reverse (other: the parking assistant on, by the plugin or the car), the notice does not need it,
 * and either the car is not in reverse or, with decoder.reverserelease (reverse_ok), R came less than
 * CAM_REVERSE_RELEASE_MS ago (reverse_ms: since when; reverse: gear 2 or engaged within the last second).
 * 1: it goes (or there is none); 0: it stays, hidden, as before. The plugin hides our page and writes PDC 1 only
 * after the answer: until the display shows up (park_at), our page still looks on screen with no camera live, and a
 * new stream must not start then, right as the camera's does. */
static inline int cam_side_park(struct cam_side* s, long long now, int other, int reverse, long long reverse_ms,
                                int reverse_ok, int notice)
{
    if (other || notice)
        return 0;
    if (reverse && !(reverse_ok && reverse_ms >= 0 && reverse_ms <= CAM_REVERSE_RELEASE_MS))
        return 0;
    s->hold = 1;
    s->park_at = now;
    return 1;
}

/* decoder.reverserelease: the car says R. Our stream goes if R came less than CAM_REVERSE_RELEASE_MS ago, no other
 * camera was live (other) and the notice does not need it. 1: hand it back now */
static inline int cam_side_reverse(struct cam_side* s, long long reverse_ms, int other, int ready, int notice)
{
    if (s->hold || !ready || other || notice || reverse_ms < 0 || reverse_ms > CAM_REVERSE_RELEASE_MS)
        return 0;
    s->hold = 1;
    return 1;
}

/* the phone's session ended: hand the stream back if nothing needs it, so a side camera opened without a phone finds
 * none (discussion 120: "also with the phone unplugged") */
static inline int cam_side_session_end(struct cam_side* s, int ready, int notice)
{
    if (!ready || s->hold || s->side || s->live || notice)
        return 0;
    s->hold = 1;
    return 1;
}

#endif
