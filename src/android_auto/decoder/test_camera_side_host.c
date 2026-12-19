/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu. GNU GPL version 3 with the additional permission in NOTICE.md (GPLv3 parts). */
/* Host test for nbt_camera_side.h: when nbt_decoder hands its stream back for the side cameras and night vision, and
 * when it may set one up again.
 *   gcc -Wall -Wextra -o test_camera_side_host test_camera_side_host.c && ./test_camera_side_host
 *
 * The timelines follow the car logs in valinet/nbt-aacp discussion 120 (F11, side cameras and 360 view) and
 * JayJay3071/nbt-android-auto issue 174 (F15, rear camera in reverse): the policy runs every 20 ms, times in ms.
 */
#include <stdio.h>
#include <string.h>
#include "nbt_camera_side.h"

static int g_bad, g_n;
static void check(int ok, const char* what)
{
    ++g_n;
    if (!ok) {
        ++g_bad;
        printf("FAIL %s\n", what);
    }
}

/* the car and the decoder as the policy sees them */
struct car {
    int side, live, reverse, ready, page;
};

/* runs the policy from `from` to `to` (excluded); the stream goes away on a hand back and comes back with the first
 * picture after a release (the phone's next key frame, at once here). Returns when the hand back came, -1: none */
static long long run(struct cam_side* s, struct car* c, long long from, long long to)
{
    long long handed = -1;
    for (long long now = from; now < to; now += 20) {
        const int act = cam_side_step(s, now, c->side, c->live, c->reverse, c->ready, c->page);
        if (act == CAM_HAND_BACK) {
            c->ready = 0;
            if (handed < 0)
                handed = now;
        }
        if (!c->ready && !cam_side_drop(s, now, c->ready, c->side || c->reverse))
            c->ready = 1;   /* a key frame set up a new stream */
    }
    return handed;
}

int main(void)
{
    struct cam_side s;
    struct car c;

    /* CarPlay on screen, the side cameras' button: our stream goes at once, none while they are open, a new one when
     * our page is back */
    memset(&s, 0, sizeof s);
    c = (struct car){0, 0, 0, 1, 1};
    run(&s, &c, 0, 1000);
    check(c.ready && !s.hold, "carplay on screen: stream kept");
    c.side = 1;
    c.page = 0;
    check(run(&s, &c, 1000, 1100) == 1000, "side camera from our page: stream handed back at once");
    run(&s, &c, 1100, 9000);
    check(!c.ready && s.hold, "side camera open: no stream of ours");
    c.side = 0;
    run(&s, &c, 9000, 9100);
    check(!c.ready && s.hold, "side camera closed, our page not back yet: still none");
    c.page = 1;
    run(&s, &c, 9100, 9200);
    check(c.ready && !s.hold, "our page back: a new stream");

    /* the rear camera on (reverse), then the side cameras over it: never at the opening, in the 400-550 ms gap only
     * when no longer in reverse (car: the rear view, then the side camera, reset the unit when ours went at once) */
    memset(&s, 0, sizeof s);
    c = (struct car){0, 1, 1, 1, 0};
    run(&s, &c, 0, 2000);
    check(c.ready, "reverse: our stream stays, hidden");
    c.side = 1;
    check(run(&s, &c, 2000, 6000) < 0, "side camera over reverse, still in reverse: stream kept");
    check(c.ready, "side camera over reverse: kept until it ends");

    /* the 360 view (PDCStatus 1, not reverse), the side cameras over it: in the gap */
    memset(&s, 0, sizeof s);
    c = (struct car){0, 1, 0, 1, 0};
    run(&s, &c, 0, 2000);
    c.side = 1;
    {
        const long long at = run(&s, &c, 2000, 4000);
        check(at >= 2000 + CAM_GAP_FROM_MS && at <= 2000 + CAM_GAP_TO_MS, "side camera over the 360 view: in the gap");
    }
    /* closed, back to our page, the parking assistant still on by the car: no new stream while it is */
    c.side = 0;
    c.page = 1;
    run(&s, &c, 4000, 10000);
    check(!c.ready, "back on our page with the parking assistant on: no new stream (the 360 camera may still run)");
    c.live = 0;
    run(&s, &c, 10000, 10000 + CAM_AFTER_LIVE_MS - 40);
    check(!c.ready, "the parking assistant just went off: still none for 700 ms");
    run(&s, &c, 10000 + CAM_AFTER_LIVE_MS - 40, 11000);
    check(c.ready && !s.hold, "700 ms after the parking assistant's off: a new stream");

    /* the parking assistant's off never comes: a new stream after 30 s of our page */
    memset(&s, 0, sizeof s);
    c = (struct car){0, 1, 0, 1, 0};
    run(&s, &c, 0, 1000);
    c.side = 1;
    run(&s, &c, 1000, 3000);
    c.side = 0;
    c.page = 1;
    run(&s, &c, 3000, 3000 + CAM_LIVE_WAIT_MAX_MS - 100);
    check(!c.ready, "no off from the car: waiting");
    run(&s, &c, 3000 + CAM_LIVE_WAIT_MAX_MS - 100, 3000 + CAM_LIVE_WAIT_MAX_MS + 200);
    check(c.ready, "no off from the car for 30 s of our page: a new stream anyway");
    /* ...but never in reverse */
    memset(&s, 0, sizeof s);
    c = (struct car){0, 1, 0, 1, 0};
    run(&s, &c, 0, 1000);
    c.side = 1;
    run(&s, &c, 1000, 3000);
    c.side = 0;
    c.page = 1;
    c.reverse = 1;
    run(&s, &c, 3000, 3000 + CAM_LIVE_WAIT_MAX_MS + 5000);
    check(!c.ready, "in reverse: no new stream however long");

    /* night vision or a side camera opened from iDrive's own pages with our stream hidden: it goes at once */
    memset(&s, 0, sizeof s);
    c = (struct car){0, 0, 0, 1, 0};
    run(&s, &c, 0, 1000);
    c.side = 1;
    check(run(&s, &c, 1000, 1100) == 1000, "camera from iDrive's pages: stream handed back at once");

    /* a side camera with no stream yet (no session): none is set up while it is open */
    memset(&s, 0, sizeof s);
    c = (struct car){1, 0, 0, 0, 1};
    run(&s, &c, 0, 2000);
    check(!c.ready && s.hold, "side camera, no stream yet: none set up");

    /* the parking assistant alone (rear camera, top view): our stream stays, hidden (no watchdog for them) */
    memset(&s, 0, sizeof s);
    c = (struct car){0, 0, 0, 1, 1};
    run(&s, &c, 0, 500);
    c.live = 1;
    c.page = 0;
    check(run(&s, &c, 500, 8000) < 0 && c.ready, "parking assistant alone: stream kept");

    /* CarPlay on screen, the 360 view's button, then the side cameras: our stream goes before the 360 view opens, so
     * none exists when it closes and the side camera starts (discussion 120's open case); the picture comes back 700 ms
     * after the parking assistant's off */
    memset(&s, 0, sizeof s);
    c = (struct car){0, 0, 0, 1, 1};
    run(&s, &c, 0, 500);
    check(cam_side_park(&s, 500, c.live, c.reverse, -1, 0, 0), "360 view from our page, not in reverse: stream goes first");
    c.ready = 0;
    /* the plugin hides our page and writes PDC 1 only after the answer: no new stream in between */
    run(&s, &c, 520, 700);
    check(!c.ready && s.hold, "parking display asked for, not shown yet: no new stream (page still on screen)");
    c.page = 0;
    c.live = 1;
    run(&s, &c, 700, 3000);
    check(!c.ready, "360 view open: no stream of ours");
    c.side = 1;
    check(run(&s, &c, 3000, 8000) < 0 && !c.ready, "side camera over the 360 view: no stream to hand back, none set up");
    c.side = 0;
    c.live = 0;
    c.page = 1;
    run(&s, &c, 8000, 8000 + CAM_AFTER_LIVE_MS + 40);
    check(c.ready && !s.hold, "back on our page after the off: a new stream");
    /* the F15's front camera: its Top View is inside the parking display, opened by its button with CarPlay on screen
     * (not in reverse): the same release before it, then the button cycles views with no stream of ours */
    memset(&s, 0, sizeof s);
    c = (struct car){0, 0, 0, 1, 1};
    run(&s, &c, 0, 500);
    check(cam_side_park(&s, 0, 0, 0, -1, 0, 0), "F15 Top View button from our page: stream goes first");
    c.ready = 0;
    c.page = 0;
    c.live = 1;
    check(run(&s, &c, 500, 20000) < 0 && !c.ready, "front camera view inside the parking display: no stream of ours");
    /* the parking display asked for never shows up: a new stream after CAM_PARK_OPEN_MAX_MS */
    memset(&s, 0, sizeof s);
    c = (struct car){0, 0, 0, 1, 1};
    check(cam_side_park(&s, 1000, 0, 0, -1, 0, 0), "parking display asked for");
    c.ready = 0;
    run(&s, &c, 1000, 1000 + CAM_PARK_OPEN_MAX_MS - 40);
    check(!c.ready, "parking display not shown yet: waiting");
    run(&s, &c, 1000 + CAM_PARK_OPEN_MAX_MS - 40, 1000 + CAM_PARK_OPEN_MAX_MS + 100);
    check(c.ready && !s.hold, "parking display never came: a new stream");
    /* in reverse, or with a camera already live, the stream stays (hidden), as before */
    memset(&s, 0, sizeof s);
    check(!cam_side_park(&s, 0, 0, 1, 40, 0, 0) && !s.hold, "parking display in reverse: stream kept");
    check(!cam_side_park(&s, 0, 1, 0, -1, 0, 0) && !s.hold, "parking display with a camera live: stream kept");
    check(!cam_side_park(&s, 0, 0, 0, -1, 0, 1) && !s.hold, "parking display with the notice up: stream kept");
    /* decoder.reverserelease: in reverse only right after R, never once the rear camera may run */
    check(cam_side_park(&s, 0, 0, 1, 40, 1, 0) && s.hold, "reverserelease: parking display 40 ms after R: stream goes");
    memset(&s, 0, sizeof s);
    check(!cam_side_park(&s, 0, 0, 1, CAM_REVERSE_RELEASE_MS + 20, 1, 0) && !s.hold,
          "reverserelease: parking display late after R: stream kept");
    check(!cam_side_park(&s, 0, 1, 1, 40, 1, 0) && !s.hold, "reverserelease: parking assistant already on: stream kept");

    /* decoder.reverserelease, the F15's rear camera (issue 174): R from CarPlay, our stream goes in the first 250 ms,
     * comes back 700 ms after the parking assistant's off */
    memset(&s, 0, sizeof s);
    c = (struct car){0, 0, 0, 1, 1};
    run(&s, &c, 0, 500);
    check(!cam_side_reverse(&s, -1, 0, 1, 0), "reverserelease: not in reverse: nothing");
    check(cam_side_reverse(&s, 20, 0, 1, 0) && s.hold, "reverserelease: R 20 ms ago: stream goes");
    c.ready = 0;
    c.reverse = c.live = 1;
    c.page = 0;
    run(&s, &c, 500, 6000);
    check(!c.ready, "reverserelease: in reverse: no stream of ours");
    c.reverse = 0;
    run(&s, &c, 6000, 9000);
    check(!c.ready, "reverserelease: out of reverse, parking assistant still on: none yet");
    c.live = 0;
    c.page = 1;
    run(&s, &c, 9000, 9000 + CAM_AFTER_LIVE_MS + 40);
    check(c.ready && !s.hold, "reverserelease: after the off: a new stream");
    memset(&s, 0, sizeof s);
    check(!cam_side_reverse(&s, CAM_REVERSE_RELEASE_MS + 20, 0, 1, 0) && !s.hold,
          "reverserelease: R seen too late: stream kept (the rear camera may run)");
    check(!cam_side_reverse(&s, 20, 1, 1, 0) && !s.hold, "reverserelease: R with the parking assistant on: kept");
    check(!cam_side_reverse(&s, 20, 0, 1, 1) && !s.hold, "reverserelease: R with the notice up: kept");

    /* the session ends: the stream goes unless a camera is live or the notice needs it */
    memset(&s, 0, sizeof s);
    check(cam_side_session_end(&s, 1, 0) && s.hold, "session end, nothing live: handed back");
    memset(&s, 0, sizeof s);
    s.live = 1;
    check(!cam_side_session_end(&s, 1, 0), "session end in reverse: kept");
    memset(&s, 0, sizeof s);
    check(!cam_side_session_end(&s, 1, 1), "session end with the notice up: kept");

    printf("%d checks, %d failed\n", g_n, g_bad);
    return g_bad != 0;
}
