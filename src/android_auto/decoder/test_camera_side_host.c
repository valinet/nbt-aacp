/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu. GNU GPL version 3 with the additional permission in NOTICE.md (GPLv3 parts). */
/* Host test for nbt_camera_side.h: when nbt_decoder hands its stream back for the side cameras and night vision, and
 * when it sets one up again.
 *   gcc -Wall -Wextra -o test_camera_side_host test_camera_side_host.c && ./test_camera_side_host
 *
 * The timelines follow the car logs in valinet/nbt-aacp discussion 120 (F11, side cameras and 360 view) and test/next
 * 85cc8d2 (BACK in R): the policy runs every 20 ms, times in ms.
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
 * picture after a release (the phone's next key frame, at once here). camera_coming's 2 is the side camera here: R
 * engaged more than 1 s before. Returns when the hand back came, -1: none;
 * *made: when a new stream was set up, -1: none */
static long long run_at(struct cam_side* s, struct car* c, long long from, long long to, long long* made)
{
    long long handed = -1;
    if (made)
        *made = -1;
    for (long long now = from; now < to; now += 20) {
        const int act = cam_side_step(s, now, c->side, c->live, c->reverse, c->ready, c->page);
        if (act == CAM_HAND_BACK) {
            c->ready = 0;
            if (handed < 0)
                handed = now;
        }
        if (!c->ready && !cam_side_drop(s, c->ready, c->side)) {
            c->ready = 1;   /* a key frame set up a new stream */
            if (made && *made < 0)
                *made = now;
        }
    }
    return handed;
}

static long long run(struct cam_side* s, struct car* c, long long from, long long to)
{
    return run_at(s, c, from, to, NULL);
}

int main(void)
{
    struct cam_side s;
    struct car c;
    long long made;

    /* CarPlay on screen, the side cameras' button: our stream goes at once, none while they are open, a new one
     * CAM_BACK_MS after our page is back */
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
    run_at(&s, &c, 9100, 12000, &made);
    check(made == 9100 + CAM_BACK_MS, "our page back: a new stream CAM_BACK_MS later");
    check(c.ready && !s.hold, "our page back: stream and pictures again");

    /* our page counted as on screen while the side camera was open (no hidden file): the wait starts at its close */
    memset(&s, 0, sizeof s);
    c = (struct car){1, 0, 0, 1, 1};
    check(run(&s, &c, 0, 100) == 0, "side camera, our page still on screen: handed back at once");
    run(&s, &c, 100, 5000);
    c.side = 0;
    run_at(&s, &c, 5000, 8000, &made);
    check(made == 5000 + CAM_BACK_MS, "side camera closed over our page: new stream CAM_BACK_MS after the close");

    /* the rear camera on (reverse), then the side cameras over it: never in reverse (car: the rear view, then the
     * side camera, reset the unit when ours went at once) */
    memset(&s, 0, sizeof s);
    c = (struct car){0, 1, 1, 1, 0};
    run(&s, &c, 0, 2000);
    check(c.ready, "reverse: our stream stays, hidden");
    c.side = 1;
    check(run(&s, &c, 2000, 6000) < 0, "side camera over reverse: stream kept");
    check(c.ready && !s.hold, "side camera over reverse: kept until it ends");
    c.side = 0;
    c.page = 1;
    run(&s, &c, 6000, 7000);
    check(c.ready && !s.hold, "after it: nothing to set up again");

    /* the 360 view (PDCStatus 1, not reverse), the side cameras over it: in the 400-550 ms gap */
    memset(&s, 0, sizeof s);
    c = (struct car){0, 1, 0, 1, 0};
    run(&s, &c, 0, 2000);
    c.side = 1;
    {
        const long long h = run(&s, &c, 2000, 4000);
        check(h >= 2000 + CAM_GAP_FROM_MS && h <= 2000 + CAM_GAP_TO_MS, "side camera over the 360 view: in the gap");
    }
    check(!c.ready && s.hold, "side camera over the 360 view: none of ours after the gap");

    /* the same, but the car goes into R before the gap: kept */
    memset(&s, 0, sizeof s);
    c = (struct car){0, 1, 0, 1, 0};
    run(&s, &c, 0, 2000);
    c.side = 1;
    run(&s, &c, 2000, 2200);
    c.reverse = 1;
    check(run(&s, &c, 2200, 4000) < 0, "side camera over the 360 view, R before the gap: stream kept");

    /* test/next 85cc8d2: BACK in R brings our page back. After a hand back the picture comes back within CAM_BACK_MS
     * there too, not only when the gear leaves R */
    memset(&s, 0, sizeof s);
    c = (struct car){1, 0, 0, 1, 0};
    run(&s, &c, 0, 3000);
    check(s.hold, "side camera: handed back");
    c.side = 0;
    c.live = 1;
    c.reverse = 1;   /* R, the rear camera on our page's place */
    run(&s, &c, 3000, 6000);
    check(!c.ready, "reverse after the side camera: none of ours while iDrive shows the camera");
    c.page = 1;      /* BACK in R */
    run_at(&s, &c, 6000, 20000, &made);
    check(made == 6000 + CAM_BACK_MS, "BACK in R after a hand back: a new stream CAM_BACK_MS later, still in R");

    /* PDCStatus 1 stays while the sensors are on (also with iDrive's parking screen left): no 30 s wait */
    memset(&s, 0, sizeof s);
    c = (struct car){1, 0, 0, 1, 0};
    run(&s, &c, 0, 3000);
    c.side = 0;
    c.live = 1;
    c.page = 1;
    run_at(&s, &c, 3000, 40000, &made);
    check(made == 3000 + CAM_BACK_MS, "our page back with PDCStatus 1 still on: a new stream CAM_BACK_MS later");

    /* our page back for less than CAM_BACK_MS, then gone again: no new stream */
    memset(&s, 0, sizeof s);
    c = (struct car){1, 0, 0, 1, 0};
    run(&s, &c, 0, 3000);
    c.side = 0;
    c.page = 1;
    run(&s, &c, 3000, 3000 + CAM_BACK_MS - 100);
    c.page = 0;
    run(&s, &c, 3000 + CAM_BACK_MS - 100, 6000);
    check(!c.ready && s.hold, "our page back only briefly: no new stream");
    c.page = 1;
    run_at(&s, &c, 6000, 9000, &made);
    check(made == 6000 + CAM_BACK_MS, "our page back again: the wait starts over");

    /* night vision or a side camera opened from another page with no stream of ours: none set up meanwhile */
    memset(&s, 0, sizeof s);
    c = (struct car){1, 0, 0, 0, 0};
    check(run(&s, &c, 0, 3000) < 0, "side camera, no stream of ours: nothing to hand back");
    check(s.hold && !c.ready, "side camera, no stream of ours: none set up");
    c.side = 0;
    c.page = 1;
    run_at(&s, &c, 3000, 6000, &made);
    check(made == 3000 + CAM_BACK_MS, "then our page: a new stream");

    /* the side camera opened again before the new stream: the wait starts over at its close */
    memset(&s, 0, sizeof s);
    c = (struct car){1, 0, 0, 1, 0};
    run(&s, &c, 0, 1000);
    c.side = 0;
    c.page = 1;
    run(&s, &c, 1000, 1500);
    c.side = 1;
    run(&s, &c, 1500, 4000);
    check(!c.ready && s.hold, "side camera again before the new stream: none");
    c.side = 0;
    run_at(&s, &c, 4000, 7000, &made);
    check(made == 4000 + CAM_BACK_MS, "closed again: CAM_BACK_MS after that close");

    /* cam_side_drop: reverse just engaged and no stream of ours: none set up right as the rear camera's starts */
    memset(&s, 0, sizeof s);
    check(cam_side_drop(&s, 0, 1), "no stream, a camera coming: dropped");
    check(!cam_side_drop(&s, 1, 1), "stream there, reverse just engaged: decoded (the window hides it)");
    check(!cam_side_drop(&s, 0, 0), "no stream, nothing coming: set one up");
    s.side = 1;
    check(cam_side_drop(&s, 1, 0), "side camera open: dropped");
    s.side = 0;
    s.hold = 1;
    check(cam_side_drop(&s, 0, 0), "handed back: dropped until our page is back");

    /* the session's end: the stream goes when nothing needs it */
    memset(&s, 0, sizeof s);
    check(cam_side_session_end(&s, 1, 0, 0) && s.hold, "session end, nothing live: handed back");
    memset(&s, 0, sizeof s);
    check(!cam_side_session_end(&s, 1, 1, 0) && !s.hold, "session end, a camera may be live: kept");
    check(!cam_side_session_end(&s, 1, 0, 1), "session end, the notice needs it: kept");
    check(!cam_side_session_end(&s, 0, 0, 0), "session end, no stream: nothing to do");
    s.side = 1;
    check(!cam_side_session_end(&s, 1, 0, 0), "session end, side camera open: the policy handles it");
    memset(&s, 0, sizeof s);
    s.hold = 1;
    check(!cam_side_session_end(&s, 1, 0, 0), "session end, already handed back: nothing to do");

    printf("%d checks, %d failed\n", g_n, g_bad);
    return g_bad != 0;
}
