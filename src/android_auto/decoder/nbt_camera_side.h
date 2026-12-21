/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu. GNU GPL version 3 with the additional permission in NOTICE.md (GPLv3 parts). */
/* nbt_camera_side.h: when nbt_decoder hands its car stream back for the side cameras and night vision, and when it sets
 * one up again (nbt_decoder.c, docs/DECODER.md "Side cameras, night vision and our stream"; host test
 * test_camera_side_host.c).
 *
 * What is known (valinet/nbt-aacp discussion 120, JayJay3071/nbt-android-auto issues 168 and 204, car logs there):
 * - iDrive turns on the window server's frame watchdog for a camera's window ("setWatchdog ... window=1052 ...
 *   enabled=1"). While a stream of ours exists, even hidden, the camera's stream is not the driving stream
 *   ("drivingStream 0"), the watchdog counts errors ("checkWatchdog ... ERROR", WatchdogInfo::nextError) and the
 *   camera's picture goes black. Seen for the side cameras in the front bumper (F10 / F11, issue 168, discussion 120,
 *   and the F34 in issue 204). The plugin's hook says when a side camera or night vision (the macro applications after
 *   the park display; on an F15 the side view button opens its front camera there) is open: /fs/ram3/nbt-aa-camera.
 * - Our stream closed, or a new one started, while another camera's stream is live (reverse, or the parking
 *   assistant with its rear camera / 360 view) stops the window server at WalServerInterface_NVIDIA.cpp(1526) and the
 *   head unit resets (discussion 120, car). So it never goes then, except in the gap between the two cameras' streams
 *   when a side camera opens over a live one: the first one's stream ends within 0.1 s, the side camera's starts 1 s
 *   later at the earliest (car: 1.0 and 9.4 s), so ours goes 400 to 550 ms after the opening, never in reverse.
 * - A new stream once our page is back and no side camera or night vision is open, CAM_BACK_MS after that: BMW's camera
 *   stream ends within a second of BACK (car 2026-12-16, system log; pdc_state.hpp pdcOverOnOurFocus). Neither the gear
 *   nor PDCStatus holds it back longer: our page in front means iDrive shows no camera (BACK in R, test/next 85cc8d2).
 */
#ifndef NBT_CAMERA_SIDE_H
#define NBT_CAMERA_SIDE_H

enum {
    CAM_GAP_FROM_MS = 400,   /* a side camera over a live camera: our stream goes this long after its opening */
    CAM_GAP_TO_MS = 550,     /* ... and no later (the side camera's stream may start after 1 s) */
    CAM_BACK_MS = 1000       /* our page back with no side camera open: a new stream this long after */
};

enum { CAM_NOTHING, CAM_HAND_BACK, CAM_RELEASE };

struct cam_side {
    int hold;            /* no stream of ours: the phone's pictures are dropped until our page is back */
    int side;            /* a side camera or night vision is open (the plugin's /fs/ram3/nbt-aa-camera) */
    long long over_at;   /* the side camera opened over a live camera, at; 0: it did not */
    long long back_at;   /* our page on screen with no side camera open since; 0: it is not */
};

/* the phone's picture is not decoded: no stream of ours now, a side camera is open, or none may be set up yet
 * (coming: reverse just engaged or a side camera, camera_coming's 2) */
static inline int cam_side_drop(const struct cam_side* s, int ready, int coming)
{
    return s->hold || s->side || (!ready && coming);
}

/* every round of the read loop (20 ms). side: the camera file exists; live: reverse or the parking assistant (gear 2,
 * the plugin's PDC 1, or the car's PDCStatus 1), a camera's stream may be live; reverse: gear 2; ready: our stream
 * exists; page: our page is on screen (no /fs/ram3/nbt-aa-hidden). What the decoder does now: hand the stream back, or
 * our page is back without it (the next key frame sets up a new one) */
static inline int cam_side_step(struct cam_side* s, long long now, int side, int live, int reverse, int ready, int page)
{
    if (side && !s->side && !s->hold && ready && live)
        s->over_at = now;
    s->side = side;
    if (!side)
        s->over_at = 0;
    if (!page || side)
        s->back_at = 0;
    else if (!s->back_at)
        s->back_at = now;
    if (!s->hold && side) {
        const long long since = now - s->over_at;
        const int may = s->over_at ? since >= CAM_GAP_FROM_MS && since <= CAM_GAP_TO_MS && !reverse : !live;
        if (may || !ready) {
            s->hold = 1;
            return ready ? CAM_HAND_BACK : CAM_NOTHING;
        }
        return CAM_NOTHING;
    }
    if (s->hold && s->back_at && now - s->back_at >= CAM_BACK_MS) {
        s->hold = 0;
        return CAM_RELEASE;
    }
    return CAM_NOTHING;
}

/* the phone's session ended: hand the stream back if nothing needs it, so a side camera opened without a phone finds
 * none (discussion 120: "also with the phone unplugged"); never while a camera may be live */
static inline int cam_side_session_end(struct cam_side* s, int ready, int live, int notice)
{
    if (!ready || s->hold || s->side || live || notice)
        return 0;
    s->hold = 1;
    return 1;
}

#endif
