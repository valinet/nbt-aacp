/* A drive played back to the phone, parked (cp_replay.c): the one player of nbt_carplay and the Android Auto session.
 * SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu
 * (license and the section 7 permission for the head unit's libraries: NOTICE.md, "GPLv3 parts")
 */
#ifndef CP_REPLAY_H
#define CP_REPLAY_H
#ifdef __cplusplus
extern "C" {
#endif

struct replay_fix {
    int lat_e7, lon_e7;
    double speed, course;   /* m/s, degrees clockwise */
};

/* Once a poll (now: monotonic ms; moves: the car moves, as the caller knows it). 1: a drive plays and *fix is its
 * point for now, to send instead of the car's position; 0: none does. phone: who gets it, for the log ("the iPhone");
 * line: a line for the caller's log, never a position. One drive per process. */
int replay_poll(long long now, int moves, const char* phone, void (*line)(const char* text), struct replay_fix* fix);

#ifdef __cplusplus
}
#endif
#endif
