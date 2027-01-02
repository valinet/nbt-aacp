/* nbt_carplay: the iDrive controller and the steering wheel keys to CarPlay.
 * SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu
 *
 * nbt_knob writes one line per event into input.fifo, as for Android Auto: "R 65536 <delta>" (turn) and
 * "K <Android key code> <1 down | 0 up>". Here they become HID reports over AirPlay's event connection:
 *   turn -> knob wheel: the turns as one report of their steps added up (127 at most a report), then a rest report;
 *   held while the iPhone has more than WHEEL_BACKLOG event messages unanswered (airplay_event_backlog), added up
 *   meanwhile, and sent once it has caught up, or after WHEEL_HOLD_MS (car 2026-12-19: one report and one rest a step
 *   left the iPhone 129 messages behind in 7 s of fast turning; it stopped reading and ended the session);
 *   NBT_KNOB_INVERT / --knob-invert turns it around
 *   tilt up / down / left / right (19-22) -> knob y -127 / +127, x -127 / +127 for TILT_MS, then rest (a nudge)
 *   push (23) -> knob select held while pressed; BACK (4) -> knob back; HOME (3) -> the Dashboard (home_next)
 *   media keys: PLAY_PAUSE 85, PLAY 126, PAUSE 127, NEXT 87, PREVIOUS 88 -> the media HID (1 play, 2 pause,
 *   3 play/pause, 4 next, 5 previous; then 0); wireless, a pause while music plays also drops the queued music and
 *   ignores what still comes until the iPhone plays again (cp_audio.c), so it stops when pressed; next / previous
 *   likewise for the iPhone's audio lead
 *   voice (84, the long press of the steering wheel button) -> Siri
 *   phone button (79, HEADSETHOOK; Android Auto drops it) -> the telephony HID (then 0): hook switch while a call
 *   rings or is held (answer / resume), drop while one is dialled or active (end); without a call nothing.
 *   Not while the car's own telephone has the call (nbt_knob: /fs/ram3/nbt-aa-call while its call connection is up):
 *   then iDrive answers / ends it over Bluetooth on the same button (car 2026-12-01: a call answered or made over
 *   CarPlay went to CarPlay, whose microphone the car's telephone holds during its call: no sound after ~4 s, no
 *   microphone; answered or made in iDrive, the call stays on Bluetooth and works)
 */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <unistd.h>
#include "cp.h"

static int g_select, g_back, g_home;

/* A tilt is the knob at the end of its travel for a moment. X and Y are absolute axes of -127..127
 * (KNOB_DESCRIPTOR), and iOS takes the middle tenth of such an axis as rest (IOHIDFamily, IOHIDEventDriver.cpp:
 * kDefaultPreferredAxisRemovalPercentage, -12..12 here), so a value of 1 never leaves the middle.
 * TILT_MS: the end of the axis for 80 ms, then rest, is the pattern reported as working in a car (the public
 * st1ng/nbtevo-carplay-advanced, src/pinch.c, an NBT Evo with the same X / Y descriptor: +-1 "moved nothing" there);
 * why 80 ms and not less is not said there. Car, 2026-12-08 (F11, iPhone 15, iOS 27.2): the focus moves in all four
 * directions. The wait is in the thread that reads input.fifo, so a key right after a tilt is sent up to 80 ms
 * later; tilts come from a hand, a few a second. */
enum { TILT = 127, TILT_MS = 80 };

static void knob(int x, int y, int wheel)
{
    unsigned char r[4];
    r[0] = (unsigned char)((g_select ? 1 : 0) | (g_home ? 2 : 0) | (g_back ? 4 : 0));
    r[1] = (unsigned char)(signed char)x;
    r[2] = (unsigned char)(signed char)y;
    r[3] = (unsigned char)(signed char)wheel;
    airplay_hid(HID_KNOB, r, 4);
}

static void media(unsigned code)
{
    unsigned char r = (unsigned char)code;
    airplay_hid(HID_MEDIA, &r, 1);
    r = 0;
    airplay_hid(HID_MEDIA, &r, 1);
}

void input_media_key(unsigned code)   /* cp.h: the media HID now, 1 play, 2 pause, 7 repeat */
{
    media(code);
}

/* the telephony HID: one byte, the index into the descriptor's usages (1 = hook switch, 3 = drop), then 0 */
static void phone(unsigned code)
{
    unsigned char r = (unsigned char)code;
    airplay_hid(HID_PHONE, &r, 1);
    r = 0;
    airplay_hid(HID_PHONE, &r, 1);
}

/* the turns read so far and not sent yet: sent by wheel_flush, at the end of what one read gave and before any key */
static int g_wheel;
static long long g_wheel_held;   /* since when turns wait for the iPhone (0: none wait) */
enum { WHEEL_BACKLOG = 4, WHEEL_HOLD_MS = 1000, WHEEL_POLL_MS = 40 };

/* A single detent after a quiet period can be waiting behind media / UI
 * requests. Recheck sooner ONLY for that detent, if all replies arrive.
 * No timer at rest, no synthetic input, no early send into a busy queue.
 * A later detent can arrive after this one has already been delivered.
 * Never switch to fast polling in the middle of a run of detents.
 * Both early policies stay off by default: a follow-up under existing
 * congestion caused longer stalls on some traces. A/B tests opt in. */
#ifndef M6_WHEEL_SINGLE
#define M6_WHEEL_SINGLE 0
#endif
#ifndef M6_WHEEL_TAIL
#define M6_WHEEL_TAIL 0
#endif
static long long last_turn_ms;
static int turn_gap_ms;
static long long wheel_sample_ms;
static int wheel_peak;

static void note_turn(long long now, int delta)
{
    const long long gap = now - last_turn_ms;
    if (!last_turn_ms || gap > 400 || gap < 0)
        turn_gap_ms = 0;
    else
        turn_gap_ms = gap ? (int)gap : 1;
    if (!M6_WHEEL_TAIL && (g_wheel || (delta != 1 && delta != -1)) && !turn_gap_ms)
        turn_gap_ms = 1;
    last_turn_ms = now;
}

static int input_poll_ms(void)
{
    if ((M6_WHEEL_SINGLE || M6_WHEEL_TAIL) && !g_opt.wireless && g_wheel && g_wheel_held) {
        const long long idle = ms_now() - last_turn_ms;
        if (M6_WHEEL_SINGLE && !turn_gap_ms && idle >= 0 && idle < 160)
            return 10;
        if (M6_WHEEL_TAIL && idle >= (turn_gap_ms ? 2 * turn_gap_ms + 80 : 0) && idle < 240)
            return 10;
    }
    return WHEEL_POLL_MS;
}

/* Input thread only. No raw key data. At most one summary per five seconds
 * of activity. HID call time ends at local submission, not screen display. */
static void wheel_stats(long long start, long long done, int force)
{
    static unsigned batches, held, forced;
    static int peak;
    static long long last, max_hold, max_send;
    ++batches;
    if (wheel_sample_ms) {
        ++held;
        if (force) ++forced;
        if (start - wheel_sample_ms > max_hold) max_hold = start - wheel_sample_ms;
    }
    if (wheel_peak > peak) peak = wheel_peak;
    if (done - start > max_send) max_send = done - start;
    if (!last || done - last >= 5000) {
        say("m6cp: wheel t=%lld batches=%u held=%u forcedHeld=%u peakPending=%d maxHoldMs=%lld maxHidCallMs=%lld",
            done, batches, held, forced, peak, max_hold, max_send);
        last = done;
        peak = 0;
        max_hold = max_send = 0;
        batches = held = forced = 0;
    }
}

/* force: a key follows (the turns go first, in their order) */
static void wheel_flush(int force)
{
    int backlog;
    long long start;
    if (!g_wheel) {
        wheel_peak = 0;
        wheel_sample_ms = 0;
        /* Preserve the original congestion deadline if turns cancel. A
         * fresh one here could add a second of lag to the next detent. */
        return;
    }
    backlog = force ? 0 : airplay_event_backlog();
    if (backlog > wheel_peak) wheel_peak = backlog;
    if (backlog > WHEEL_BACKLOG) {
        const long long now = ms_now();
        if (!wheel_sample_ms) wheel_sample_ms = now;
        if (!g_wheel_held)
            g_wheel_held = now;
        if (now - g_wheel_held < WHEEL_HOLD_MS)
            return;   /* the iPhone is behind: added up until it catches up (input_thread asks again) */
    }
    start = ms_now();
    g_wheel_held = 0;
    while (g_wheel) {
        const int step = g_wheel > 127 ? 127 : g_wheel < -127 ? -127 : g_wheel;
        knob(0, 0, step);
        g_wheel -= step;
    }
    knob(0, 0, 0);
    wheel_stats(start, ms_now(), force);
    wheel_peak = 0;
    wheel_sample_ms = 0;
}

/* HOME (MENU, the long push) is CarPlay's Dashboard in one press, from anywhere (owner 2026-12-31). The iPhone's own home
 * key toggles: it closes an app to the page it was opened from, and swaps the icon page and the Dashboard. BACK on those
 * two pages always goes to the Dashboard, and on it the iPhone answers "oem:back" (within 40 ms in the car) and stays
 * (iOS 18.2 and 26.1 alike). So: home, and BACK once the page stands still, as it takes no key while it moves. With the
 * Dashboard on screen as far as we know, BACK alone: answered, nothing has moved; not answered, it was something else. */
enum { HOME_MOVES_MS = 700, HOME_ANSWER_MS = 200 };
static volatile int g_dashboard;   /* on screen, by our last HOME or the iPhone's answer; 0 once something may have opened */
static long long g_home_due;       /* the next step of a HOME, 0: none */
static volatile int g_home_asked;  /* that step: 1 = was BACK answered, 0 = BACK now, -1 = an app was asked for: none */

void input_dashboard(int on)
{
    g_dashboard = on;
    if (!on)
        g_home_asked = -1;
}

static void tap(int* key)
{
    *key = 1;
    knob(0, 0, 0);
    *key = 0;
    knob(0, 0, 0);
}

static void home_next(void)
{
    if (!g_home_due || ms_now() < g_home_due)
        return;
    g_home_due = 0;
    if (g_home_asked < 0)
        return;
    if (!g_home_asked) {
        tap(&g_back);
        g_dashboard = 1;
        say("input: HOME: then BACK, the Dashboard");
    } else if (!g_dashboard) {
        tap(&g_home);
        g_home_asked = 0;
        g_home_due = ms_now() + HOME_MOVES_MS;
        say("input: HOME");
    } else
        say("input: HOME: the Dashboard was on screen");
}

static void line(const char* l)
{
    unsigned code;
    int value;
    if (sscanf(l, "R %u %d", &code, &value) == 2) {
        if ((M6_WHEEL_SINGLE || M6_WHEEL_TAIL) && !g_opt.wireless && value)
            note_turn(ms_now(), value);
        g_wheel += g_opt.knob_invert ? -value : value;
        return;
    }
    wheel_flush(1);   /* a key after turns: the turns first, in their order */
    if (sscanf(l, "K %u %d", &code, &value) != 2)
        return;
    if (value && (code == 85 || code == 126 || code == 127 || code == 87 || code == 88))
        audio_key_ms = ms_now();   /* the driver's media key: no more play after a call (cp_audio.c) */
    else if (value)
        g_home_due = 0;   /* a key for the screen right after HOME: the driver has gone on */
    switch (code) {
    case 19:
    case 20:
    case 21:
    case 22:
        if (value) {
            knob(code == 21 ? -TILT : code == 22 ? TILT : 0, code == 19 ? -TILT : code == 20 ? TILT : 0, 0);
            usleep(TILT_MS * 1000);
            knob(0, 0, 0);
        }
        break;
    case 23:
        g_select = value != 0;
        g_dashboard = 0;
        knob(0, 0, 0);
        break;
    case 4:
        g_back = value != 0;
        knob(0, 0, 0);
        break;
    case 3:
        if (value) {
            g_home_asked = 1;
            g_home_due = ms_now();
            if (g_dashboard) {
                g_dashboard = 0;
                tap(&g_back);
                g_home_due += HOME_ANSWER_MS;
            }
            home_next();
        }
        break;
    case 85:
        if (value) {
            media(3);
            if (audio_playing)   /* this press pauses */
                audio_media_pause();
            else
                audio_media_resume();
        }
        break;
    case 126:
        if (value) {
            media(1);
            audio_media_resume();
        }
        break;
    case 127:
        if (value) {
            media(2);
            if (audio_playing)
                audio_media_pause();
        }
        break;
    case 87:
        if (value) {
            media(4);
            if (audio_playing)
                audio_media_skip();
        }
        break;
    case 88:
        if (value) {
            media(5);
            if (audio_playing)
                audio_media_skip();
        }
        break;
    case 84:
        if (value)
            airplay_siri();
        break;
    case 65537:   /* MEDIA (nbt_knob, "Forward to CarPlay / Android Auto": MEDIA): CarPlay's Now Playing screen
                     * (nowplaying:, the current music / audio app; carplay.media-url replaces it). */
        if (value) {
            char url[96] = "nowplaying:", b[96];
            const int k = file_read("/var/opt/hmi/data/rw/NbtAndroidAutoRT/carplay.media-url", b, sizeof(b) - 1);
            if (k > 0) {
                b[k] = 0;
                b[strcspn(b, "\r\n")] = 0;
                if (b[0])
                    snprintf(url, sizeof(url), "%s", b);
            }
            airplay_request_ui(url);
            say("input: MEDIA: the iPhone asked for %s (carplay.media-url replaces it)", url);
        }
        break;
    case 65538:   /* NAVIGATION (nbt_knob, "NAV to CarPlay / Android Auto"): the navigation app, requestUI maps: */
        if (value) {
            char url[96] = "maps:", b[96];
            const int k = file_read("/var/opt/hmi/data/rw/NbtAndroidAutoRT/carplay.nav-url", b, sizeof(b) - 1);
            if (k > 0) {
                b[k] = 0;
                b[strcspn(b, "\r\n")] = 0;
                if (b[0])
                    snprintf(url, sizeof(url), "%s", b);
            }
            airplay_request_ui(url);
            say("input: NAV: the iPhone asked for %s (requestUI; carplay.nav-url replaces it)", url);
        }
        break;
    case 79:
        if (value && access("/fs/ram3/nbt-aa-call", F_OK) == 0)
            say("input: phone button, call %d: the car's telephone has it, iDrive answers / ends it", g_call_status);
        else if (value) {
            const int st = g_call_status;
            /* car 2026-11-27: the hook switch answers a ringing call and resumes a held one, but on an active call
             * it sometimes ended it and sometimes put it on hold; Drop ends it (and cancels a call being dialled) */
            if (st == 2 || st == 5) {
                say("input: phone button, call %d: hook switch", st);
                phone(1);
            } else if (st == 1 || st == 3 || st == 4) {
                say("input: phone button, call %d: drop", st);
                phone(3);
            } else
                say("input: phone button, no call");
        }
        break;
    default:
        break;
    }
}

/* what waits for its time: turns while the iPhone is behind, the next step of a HOME */
static void waiting(void)
{
    if (airplay_connected()) {
        wheel_flush(0);
        home_next();
    } else {
        g_wheel = g_home_due = 0;
        g_wheel_held = last_turn_ms = wheel_sample_ms = 0;
        turn_gap_ms = wheel_peak = 0;
    }
}

/* A line longer than the buffer (nbt_knob's are under 50 bytes) is skipped up to its end and the lines after it are
 * read as usual (2026-12-03; before, its start was dropped and its tail read as a line of its own), as the GPL fork of
 * this code ("Modified by OrpheeGT") skips an oversized message of its link instead of ending. */
static void* input_thread(void* arg)
{
    char buf[512];
    unsigned n = 0, skipped = 0;
    long long next_check = 0;
    int fd, skipping = 0;
    (void)arg;
    /* read and write: the FIFO never reports end of file while nbt_knob is restarted */
    fd = open(g_opt.input, O_RDWR);
    if (fd < 0) {
        say("input: %s: %s (no knob)", g_opt.input, strerror(errno));
        return 0;
    }
    say("input: key lines from %s", g_opt.input);
    while (!g_stop) {
        ssize_t r;
        char *p, *e;
        if (n >= sizeof(buf) - 1) {   /* no line end in a full buffer: the rest of this line is skipped too */
            if (!skipping && skipped++ < 5)
                say("input: a line longer than %u bytes: skipped", (unsigned)sizeof(buf) - 1);
            skipping = 1;
            n = 0;
        }
        if (g_wheel || g_home_due) {
            fd_set rd;
            int ready, poll_ms = g_home_due ? WHEEL_POLL_MS : input_poll_ms();
            const long long now = ms_now();
            struct timeval tv;
            if (!next_check)
                next_check = now + WHEEL_POLL_MS;
            if (next_check <= now) {
                next_check = 0;
                waiting();
                continue;
            }
            if (next_check - now < poll_ms)
                poll_ms = (int)(next_check - now);
            tv.tv_sec = 0;
            tv.tv_usec = poll_ms * 1000;
            FD_ZERO(&rd);
            FD_SET(fd, &rd);
            ready = select(fd + 1, &rd, 0, 0, &tv);
            if (ready < 0) {
                if (errno == EINTR)
                    continue;   /* no readable FIFO promised: do not enter blocking read */
                say("input: select: %s", strerror(errno));
                break;
            }
            if (!ready) {
                /* Do not send a new pair into a queue that is still busy on
                 * an early check. Preserve the ordinary 40 ms checks. */
                if (poll_ms < WHEEL_POLL_MS && ms_now() < next_check && airplay_event_backlog() > 0)
                    continue;
                next_check = 0;
                waiting();
                continue;
            }
        }
        /* Keep the timed wait across an interrupted read. */
        r = read(fd, buf + n, sizeof(buf) - 1 - n);
        if (r < 0 && errno == EINTR)
            continue;
        if (r <= 0)
            break;
        next_check = 0;
        n += (unsigned)r;
        buf[n] = 0;
        p = buf;
        while ((e = strchr(p, '\n')) != 0) {
            *e = 0;
            if (skipping)   /* the end of the skipped line */
                skipping = 0;
            else if (airplay_connected())
                line(p);
            p = e + 1;
        }
        waiting();
        n = (unsigned)(buf + n - p);
        memmove(buf, p, n);
    }
    close(fd);
    return 0;
}

void input_start(void)
{
    pthread_t t;
    if (!g_opt.input || !g_opt.input[0])
        return;
    if (!pthread_create(&t, 0, input_thread, 0))
        pthread_detach(t);
}
