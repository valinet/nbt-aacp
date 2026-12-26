/* nbt_carplay: the iPhone's play queue over iAP2: the file transfer that carries it, and what is in it.
 * SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 the NBT Android Auto contributors
 *
 * No car code and no link in here; cp_iap2.c uses it, test_iap2_queue_host.c runs it on a PC.
 *
 * StartNowPlayingUpdates (5000) can ask for the queue itself beside its index and count: playback attribute 14 (is
 * there a list), 15 (the file transfer that brings it) and 17 with a u32 (how many songs around the one playing at
 * most, 0 = all), and group 2 with what each song shall carry (0 persistent id, 1 title, 12 artist). The iPhone then
 * sends the list as a file on session 12, which our SYN has always declared. SetNowPlayingInformation (5003) makes it
 * play a song of it: 1 the queue index u32; 2 the start of the window u32, ffffffff = around the song playing.
 * From open code and notes, none of it from Apple's papers: the messages and what iOS checks in them:
 * iamr0s/carvex-carplay-research (GPL-3.0; accessoryd of iOS 27) and usenocturne/nocturne; the file transfer and the
 * list's layout: rGnng/iap2tab5 (runs with an iPod touch); the transfer's names: cfraz89/slipstream (a Wireshark
 * dissector). In a CarPlay session an iPhone was seen to announce list files (LSJKC/carlife-to-carplay, an iPhone's
 * log); a list with titles there has not been seen by anyone known here: queue-probe (cp_iap2.c) is to show it.
 *
 * A file transfer: datagrams [id][op][data]. The iPhone: setup (04: size u64, type u16), then the data (00, first
 * piece +80, last +40). We: start (01) after the setup, success (05) after the last piece, or failure (06). */
#ifndef CP_QUEUE_H
#define CP_QUEUE_H
#include <stdlib.h>
#include <string.h>

enum { QF_DATA = 0, QF_START = 1, QF_CANCEL = 2, QF_SETUP = 4, QF_SUCCESS = 5, QF_FAILURE = 6, QF_LAST = 0x40,
       QF_FIRST = 0x80 };
enum { QT_IDS = 3, QT_ITEMS = 6 };   /* the queue as persistent ids only; as items with what group 2 asked for */
enum { Q_FILE_MAX = 1 << 20, Q_STALL_MS = 15000 };
/* what a datagram meant */
enum { Q_NOTHING, Q_OTHER, Q_BEGUN, Q_DONE, Q_ENDED, Q_BAD, Q_TOO_BIG };

/* the one transfer taken at a time: a newer list replaces one still on its way */
struct q_file {
    int on;
    unsigned id, type, n, cap;
    unsigned long long size;   /* from the setup, 0: not said */
    unsigned char* d;
    long long at;              /* its latest datagram */
};

static void q_file_free(struct q_file* f)
{
    free(f->d);
    memset(f, 0, sizeof(*f));
}

/* one datagram from the iPhone; types: the types taken, a bit each. *reply: the op to answer with, 0 = none. Q_DONE:
 * f->d, f->n are the whole file, until the next call */
static int q_file_in(struct q_file* f, const unsigned char* p, unsigned n, unsigned types, long long now, unsigned* reply)
{
    unsigned op, last, i;
    *reply = 0;
    if (n < 2)
        return Q_NOTHING;
    op = p[1] & 0x0f;
    if (op == QF_SETUP) {
        unsigned long long size = 0;
        unsigned type;
        if (n < 12)
            return Q_NOTHING;
        for (i = 0; i < 8; ++i)
            size = size << 8 | p[2 + i];
        type = (unsigned)p[10] << 8 | p[11];
        if (type > 31 || !(types & 1u << type))
            return Q_OTHER;   /* not answered, as every transfer before */
        q_file_free(f);
        if (size > Q_FILE_MAX) {
            *reply = QF_CANCEL;
            return Q_TOO_BIG;
        }
        f->on = 1;
        f->id = p[0];
        f->type = type;
        f->size = size;
        f->at = now;
        *reply = QF_START;
        return Q_BEGUN;
    }
    if (!f->on || p[0] != f->id)
        return Q_NOTHING;
    f->at = now;
    if (op == QF_CANCEL || op == QF_FAILURE) {
        q_file_free(f);
        return Q_ENDED;
    }
    if (op != QF_DATA)
        return Q_NOTHING;
    if (p[1] & QF_FIRST)
        f->n = 0;
    last = p[1] & QF_LAST;
    p += 2;
    n -= 2;
    if (n > Q_FILE_MAX - f->n || (f->size && f->n + n > f->size)) {
        q_file_free(f);
        *reply = QF_FAILURE;
        return Q_TOO_BIG;
    }
    if (f->n + n > f->cap) {
        unsigned cap = f->cap ? f->cap : 8192;
        unsigned char* d;
        while (cap < f->n + n)
            cap *= 2;
        if (!(d = (unsigned char*)realloc(f->d, cap))) {
            q_file_free(f);
            *reply = QF_FAILURE;
            return Q_BAD;
        }
        f->d = d;
        f->cap = cap;
    }
    if (n)
        memcpy(f->d + f->n, p, n);
    f->n += n;
    if (!last)
        return Q_NOTHING;
    if (f->size && f->n != f->size) {
        q_file_free(f);
        *reply = QF_FAILURE;
        return Q_BAD;
    }
    f->on = 0;
    *reply = QF_SUCCESS;
    return Q_DONE;
}

/* a transfer that stopped halfway: 1 once, and it is forgotten */
static int q_file_stalled(struct q_file* f, long long now)
{
    if (!f->on || now - f->at < Q_STALL_MS)
        return 0;
    q_file_free(f);
    return 1;
}

/* A list of items (type 6): 0 count u32, 1 index of the first u32, then one group per song (2). Read by shape, not
 * by the group's number: 0 and 1 with four bytes are the numbers, everything else is a song; a second persistent id
 * (0) or title (1) in one group starts the next song. */
struct q_list {
    int start_known;
    unsigned count, start;   /* as the iPhone says them */
    unsigned songs, titles;  /* in the file: the songs, and how many of them have a title */
};
/* called for each song in turn; title = 0 without one (n: its bytes, a closing NUL may be among them) */
typedef void (*q_song)(void* ctx, unsigned k, const unsigned char* title, unsigned n);

static unsigned q_u16(const unsigned char* p) { return (unsigned)p[0] << 8 | p[1]; }
static unsigned q_u32(const unsigned char* p) { return q_u16(p) << 16 | q_u16(p + 2); }

/* 0, or -1 for a file that is not whole parameters */
static int q_list_read(const unsigned char* d, unsigned n, struct q_list* q, q_song song, void* ctx)
{
    unsigned a = 0;
    memset(q, 0, sizeof(*q));
    while (a < n) {
        unsigned len, id, b, open = 0, seen = 0, tn = 0;
        const unsigned char *g, *title = 0;
        if (n - a < 4 || (len = q_u16(d + a)) < 4 || len > n - a)
            return -1;
        id = q_u16(d + a + 2);
        g = d + a + 4;
        a += len;
        len -= 4;
        if (len == 4 && id < 2) {
            if (id == 0)
                q->count = q_u32(g);
            else {
                q->start = q_u32(g);
                q->start_known = 1;
            }
            continue;
        }
        for (b = 0; b < len || open;) {
            unsigned pl = 0, pid = 0;
            if (b < len) {
                if (len - b < 4 || (pl = q_u16(g + b)) < 4 || pl > len - b)
                    return -1;
                pid = q_u16(g + b + 2);
            }
            if (open && (b >= len || (pid < 2 && (seen & 1u << pid)))) {   /* the song before is whole */
                if (song)
                    song(ctx, q->songs, title, tn);
                ++q->songs;
                q->titles += title != 0;
                title = 0;
                open = seen = tn = 0;
                if (b >= len)
                    break;
            }
            open = 1;
            if (pid < 2)
                seen |= 1u << pid;
            if (pid == 1 && pl > 4 && g[b + 4]) {
                title = g + b + 4;
                tn = pl - 4;
            }
            b += pl;
        }
        if (!len) {   /* a song nothing is known of */
            if (song)
                song(ctx, q->songs, 0, 0);
            ++q->songs;
        }
    }
    return 0;
}

/* the part of the list for the cluster: at most Q_ROWS songs around the one playing. A part once chosen stays while
 * Q_MARGIN songs on either side of it are left (or the list ends there), so that the file is not written again at
 * every song. first / rows: songs of the list, 0-based */
enum { Q_ROWS = 200, Q_MARGIN = 40 };
static void q_part(unsigned songs, unsigned playing, unsigned* first, unsigned* rows)
{
    if (*rows && *first + *rows <= songs && playing >= *first && playing < *first + *rows &&
        (!*first || playing - *first >= Q_MARGIN) &&
        (*first + *rows == songs || *first + *rows - playing > Q_MARGIN))
        return;
    *rows = songs < Q_ROWS ? songs : Q_ROWS;
    *first = playing < *rows / 2 ? 0 : playing - *rows / 2;
    if (*first + *rows > songs)
        *first = songs - *rows;
}

/* is the song playing so near an end of what the iPhone sent that it should send the part around it? */
static int q_centre(unsigned start, unsigned songs, unsigned playing, unsigned count)
{
    if (playing < start || playing - start >= songs)
        return 1;
    return (start && playing - start < Q_MARGIN) || (start + songs < count && start + songs - playing <= Q_MARGIN);
}

/* s cut to at most max bytes, never within a UTF-8 character */
static void q_cut(char* s, unsigned max)
{
    unsigned n = (unsigned)strlen(s);
    if (n <= max)
        return;
    n = max;
    while (n && ((unsigned char)s[n] & 0xc0) == 0x80)
        --n;
    s[n] = 0;
}
#endif
