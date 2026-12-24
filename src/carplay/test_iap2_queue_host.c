/* nbt_carplay host test: the iPhone's play queue over iAP2 (cp_queue.h, and its use in cp_iap2.c).
 * SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 the NBT Android Auto contributors
 *
 *   gcc -std=gnu99 -Wall -Wextra -pthread -Isrc/carplay src/carplay/test_iap2_queue_host.c src/carplay/cp_location.c \
 *       src/carplay/cp_dr.c src/carplay/cp_loc_feed.c -lm -o test_iap2_queue
 *   mkdir -p /tmp/nbt-tests/queue && ./test_iap2_queue        (exit 0 = every check passed)
 *
 * Plays the iPhone against iap2_run(), as test_iap2_location_host.c does (that one also proves that with neither file
 * there every byte sent is as before). The messages are made up after the sources named in cp_queue.h: they show that
 * the code does what those say, not that an iPhone does. All songs are made up.
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#define TEST_DIR "/tmp/nbt-tests/queue/"
#define QUEUE_RT TEST_DIR
#define QUEUE_RAM TEST_DIR
#define QUEUE_ANSWER_MS 400
#include "cp_iap2.c"

struct cp_options g_opt;
volatile int g_stop;
static int g_failed, g_checks;

static void check(const char* what, int ok)
{
    ++g_checks;
    if (!ok) {
        printf("FAIL %s\n", what);
        g_failed = 1;
    }
}

/* ---- what cp_iap2.c takes from the other parts ---- */
static char g_said[400000];
void say(const char* fmt, ...)
{
    const size_t n = strlen(g_said);
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(g_said + n, sizeof(g_said) - n - 1, fmt, ap);
    va_end(ap);
    strcat(g_said, "\n");
}
void hexdump(const char* w, const void* b, unsigned n) { (void)w; (void)b; (void)n; }
void cp_step(int rank, const char* fmt, ...) { (void)rank; (void)fmt; }
long long ms_now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000LL + t.tv_nsec / 1000000;
}
void put16(unsigned char* p, unsigned v) { p[0] = (unsigned char)(v >> 8); p[1] = (unsigned char)v; }
void put32(unsigned char* p, unsigned v) { put16(p, v >> 16); put16(p + 2, v & 0xffff); }
unsigned get16(const unsigned char* p) { return (unsigned)p[0] << 8 | p[1]; }
unsigned get32(const unsigned char* p) { return get16(p) << 16 | get16(p + 2); }
int file_read(const char* path, void* buf, unsigned size)
{
    FILE* f = fopen(path, "rb");
    int n;
    if (!f)
        return -1;
    n = (int)fread(buf, 1, size, f);
    fclose(f);
    return n;
}
static char g_now[400];   /* nbt-cp-nowplaying as written last */
int file_write(const char* path, const void* d, unsigned n)
{
    if (!strcmp(path, "/fs/ram3/nbt-cp-nowplaying"))
        snprintf(g_now, sizeof(g_now), "%.*s", (int)n, (const char*)d);
    FILE* f = strncmp(path, "/fs/", 4) ? fopen(path, "wb") : 0;
    if (!f)
        return -1;
    fwrite(d, 1, n, f);
    return fclose(f);
}
int state_read(const char* name, void* buf, unsigned size) { (void)name; (void)buf; (void)size; return -1; }
int state_write(const char* name, const void* d, unsigned n) { (void)name; (void)d; (void)n; return 0; }
void flag_set(const char* path, const char* t) { (void)path; (void)t; }
void flag_clear(const char* path) { if (!strncmp(path, TEST_DIR, strlen(TEST_DIR))) unlink(path); }
void cp_reached(int step) { (void)step; }
int usb_gone(void) { return 0; }
int acp_cert(const unsigned char** c, unsigned* n) { *c = (const unsigned char*)"cert"; *n = 4; return 0; }
int acp_sign(const unsigned char* c, unsigned n, unsigned char* s, unsigned* sl) { (void)c; (void)n; s[0] = 1; *sl = 1; return 0; }
void airplay_tunnel_ready(void) {}
int airplay_event_backlog(void) { return 0; }
int airplay_sessions(void) { return 0; }
long long wifi_link_lease_ms(void) { return 0; }
long long wifi_link_heard_ms(void) { return 0; }
void wifi_link_ask(void) {}
void mdns_reannounce(void) {}
void audio_track_changed(void) {}
void audio_set_playing(int p) { (void)p; }
void audio_call_state(int on) { (void)on; }
void tel_call_state(int st, int dir, const unsigned char* u, unsigned n) { (void)st; (void)dir; (void)u; (void)n; }

/* ---- made-up queues ---- */
struct queue { unsigned count, start, songs; int flat, bare, no_start; const char* fmt; };

static const char* title_of(const struct queue* q, unsigned index)
{
    static char t[4000];
    snprintf(t, sizeof(t), q->fmt ? q->fmt : "Song %u", index);
    return t;
}

/* the list file (type 6): count, first, a group per song (flat: all songs in one group, as one reader takes it) */
static unsigned char* made_list(const struct queue* q, unsigned* n)
{
    unsigned char* b = (unsigned char*)malloc(64 + q->songs * 4100u);
    static unsigned char g[70000];
    unsigned at = 0, gn = 0, i;
    at = prm_u32(b, at, 0, q->count);
    if (!q->no_start)
        at = prm_u32(b, at, 1, q->start);
    for (i = 0; i < q->songs; ++i) {
        const unsigned char id[8] = {1, 2, 3, 4, 5, 6, (unsigned char)(i >> 8), (unsigned char)i};
        if (!q->flat)
            gn = 0;
        gn = prm(g, gn, 0, id, 8);
        if (!q->bare) {
            gn = prm_str(g, gn, 1, title_of(q, q->start + i));
            gn = prm_str(g, gn, 12, "Artist");
        }
        if (!q->flat || i + 1 == q->songs)
            at = prm(b, at, 2, g, gn);
    }
    *n = at;
    return b;
}

/* ---- the iPhone ---- */
struct sent { unsigned id, n; unsigned char* p; };
struct phone {
    unsigned char in[400000];
    unsigned inn, seq, theirs, up;
    struct sent sent[200];   /* our messages; id 1 = a datagram of session 12 */
    unsigned n;
    int rejects;             /* identifications to reject first ... */
    const unsigned char* refused;   /* ... with these parameters */
    unsigned refused_n;
    int silent;              /* no 5001 after the request for the queue */
    int mute;                /* no 5001 at all */
    int bt;
    const struct queue* q;   /* sent once asked for */
    unsigned playing, file_type, file_id;
    long long until;
    void (*step)(struct phone*, int);   /* once nothing is on its way any more: 0, 1, 2, ... */
    int steps;
    unsigned char* out;      /* the file on its way */
    unsigned out_n, out_at;
    int started, whole;
};

static void packet(struct phone* p, unsigned control, unsigned session, const unsigned char* d, unsigned n)
{
    unsigned char* f = p->in + p->inn;
    const unsigned len = 9 + (n ? n + 1 : 0);
    if (p->inn + len > sizeof(p->in)) {
        check("the test's buffer", 0);
        return;
    }
    f[0] = 0xff; f[1] = 0x5a;
    put16(f + 2, len);
    f[4] = (unsigned char)control;
    f[5] = (unsigned char)p->seq;
    f[6] = (unsigned char)p->theirs;
    f[7] = (unsigned char)session;
    f[8] = csum(f, 8);
    if (n) {
        memcpy(f + 9, d, n);
        f[9 + n] = csum(d, n);
    }
    p->inn += len;
}

static void message(struct phone* p, unsigned id, const unsigned char* d, unsigned n)
{
    unsigned char m[5100];
    m[0] = m[1] = 0x40;
    put16(m + 2, n + 6);
    put16(m + 4, id);
    if (n)
        memcpy(m + 6, d, n);
    p->seq = (p->seq + 1) & 0xff;
    packet(p, 0x40, CONTROL, m, n + 6);
}

static void datagram(struct phone* p, unsigned id, unsigned op, const unsigned char* d, unsigned n)
{
    unsigned char m[2100];
    m[0] = (unsigned char)id;
    m[1] = (unsigned char)op;
    if (n)
        memcpy(m + 2, d, n);
    p->seq = (p->seq + 1) & 0xff;
    packet(p, 0x40, FILES, m, n + 2);
}

static void setup(struct phone* p, unsigned id, unsigned type, unsigned long long size)
{
    unsigned char s[10];
    put32(s, (unsigned)(size >> 32));
    put32(s + 4, (unsigned)size);
    put16(s + 8, type);
    datagram(p, id, QF_SETUP, s, 10);
}

/* NowPlayingUpdate: the song and its place; list 1 / 0: attribute 14, with 15 = file; -1: neither */
static void playing(struct phone* p, const char* title, unsigned index, unsigned count, int list, unsigned file)
{
    unsigned char b[5000], g[4900];
    unsigned gn = prm_str(g, 0, 1, title), at = prm(b, 0, 0, g, gn);
    gn = prm_u8(g, 0, 0, 1);
    gn = prm_u32(g, gn, 2, index);
    gn = prm_u32(g, gn, 3, count);
    gn = prm_str(g, gn, 7, "Music");
    if (list >= 0) {
        gn = prm_u8(g, gn, 14, (unsigned)list);
        if (list)
            gn = prm_u8(g, gn, 15, file);
        gn = prm(g, gn, 17, 0, 0);
    }
    at = prm(b, at, 1, g, gn);
    message(p, 0x5001, b, at);
}

/* the queue as an iPhone would send it: the update that names the file, the file's setup; its data after our start */
static void queue_out(struct phone* p, const struct queue* q, unsigned index)
{
    free(p->out);
    p->q = q;
    p->playing = index;
    p->out = made_list(q, &p->out_n);
    p->out_at = 0;
    p->started = p->whole = 0;
    p->file_id = p->file_id ? p->file_id + 1 : 0x81;
    playing(p, title_of(q, index), index, q->count, 1, p->file_id);
    setup(p, p->file_id, p->file_type ? p->file_type : QT_ITEMS, p->out_n);
}

static int phone_write(void* ctx, const unsigned char* b, unsigned n)
{
    static const unsigned char syn[10] = {1, 40, 0xff, 0xff, 0, 0, 0, 0, 0, 0}, marker[6] = {0xff, 0x55, 2, 0, 0xee, 0x10};
    struct phone* p = (struct phone*)ctx;
    struct sent* s = &p->sent[p->n];
    if (b[0] == 0xff && b[1] == 0x55) {
        memcpy(p->in + p->inn, marker, 6);
        p->inn += 6;
        return 0;
    }
    p->theirs = b[5];
    if (b[4] == 0x80) {
        p->seq = 7;
        packet(p, 0xc0, 0, syn, 10);
        return 0;
    }
    if (n <= 9) {
        if (!p->up) {
            p->up = 1;
            packet(p, 0x40, 0, 0, 0);
            message(p, 0x1d00, 0, 0);
        }
        return 0;
    }
    if (p->n == sizeof(p->sent) / sizeof(p->sent[0]))
        return 0;
    ++p->n;
    if (b[7] == FILES) {
        s->id = 1;
        s->n = n - 10;
    } else {
        s->id = get16(b + 13);
        s->n = n - 16;
    }
    s->p = (unsigned char*)malloc(s->n + 1);
    memcpy(s->p, b + (b[7] == FILES ? 9 : 15), s->n);
    if (s->id == 1) {
        packet(p, 0x40, 0, 0, 0);
        if (s->n == 2 && s->p[0] == p->file_id && s->p[1] == QF_START)
            p->started = 1;
        if (s->n == 2 && s->p[0] == p->file_id && s->p[1] == QF_SUCCESS)
            p->whole = 1;
    } else if (s->id == 0x1d01) {
        if (p->rejects-- > 0)
            message(p, 0x1d03, p->refused, p->refused_n);
        else {
            message(p, 0x1d02, 0, 0);
            message(p, 0xaa05, 0, 0);
        }
    } else if (s->id == 0x5000) {
        unsigned len, l2;
        const unsigned char* g = prm_find(s->p, s->n, 1, &len);
        packet(p, 0x40, 0, 0, 0);
        if (p->mute)
            return 0;
        if (!prm_find(g, len, 14, &l2))
            playing(p, title_of(p->q ? p->q : &(struct queue){0, 0, 0, 0, 0, 0, 0}, p->playing), p->playing,
                    p->q ? p->q->count : 0, -1, 0);
        else if (!p->silent && p->q)
            queue_out(p, p->q, p->playing);
        else if (!p->silent)
            playing(p, "Song 0", 0, 0, 0, 0);
    } else
        packet(p, 0x40, 0, 0, 0);
    return 0;
}

static int phone_read(void* ctx, unsigned char* b, unsigned n, unsigned ms)
{
    struct phone* p = (struct phone*)ctx;
    (void)ms;
    if (!p->inn && p->out && p->started && p->out_at <= p->out_n) {   /* some pieces of the file */
        int k;
        for (k = 0; k < 20 && p->out_at <= p->out_n; ++k) {
            const unsigned left = p->out_n - p->out_at, m = left < 1400 ? left : 1400;
            datagram(p, p->file_id, (p->out_at ? 0 : QF_FIRST) | (m == left ? QF_LAST : 0), p->out + p->out_at, m);
            p->out_at += m == left ? m + 1 : m;
        }
    }
    if (!p->inn) {
        if (ms_now() >= p->until)
            return -1;
        if (p->step && p->up && (p->whole || p->silent || p->mute || !p->q || p->file_type == 31))
            p->step(p, p->steps++);
        if (!p->inn) {
            usleep(5000);
            return 0;
        }
    }
    if (n > p->inn)
        n = p->inn;
    memcpy(b, p->in, n);
    memmove(p->in, p->in + n, p->inn - n);
    p->inn -= n;
    return (int)n;
}

static struct phone* fresh(const struct queue* q, unsigned index)
{
    static struct phone* p;
    if (p) {
        while (p->n)
            free(p->sent[--p->n].p);
        free(p->out);
    }
    free(p);
    p = (struct phone*)calloc(1, sizeof(*p));
    p->q = q;
    p->playing = index;
    memset(&g_np, 0, sizeof(g_np));
    g_np.index = ~0u;
    g_said[0] = 0;
    return p;
}

static void run(struct phone* p, int mode, int ms)
{
    struct iap2_io io = {phone_write, phone_read, 0};
    struct iap2_carplay cp;
    memset(&cp, 0, sizeof(cp));
    cp.address = "fe80::1"; cp.port = 7000; cp.mac = "02:00:00:00:00:01"; cp.public_key = "ab"; cp.source_version = "1";
    cp.ncm_interface = 3; cp.wireless = mode != IAP2_WIRED;
    cp.ssid = "NBT"; cp.passphrase = "secret12"; cp.channel = 36; cp.security = 2;
    io.ctx = p;
    p->until = ms_now() + ms;
    iap2_run(&io, &cp, mode);
}

static const struct sent* sent(const struct phone* p, unsigned id, unsigned k)
{
    unsigned i;
    for (i = 0; i < p->n; ++i)
        if (p->sent[i].id == id && !k--)
            return &p->sent[i];
    return 0;
}
static unsigned count(const struct phone* p, unsigned id)
{
    unsigned k = 0;
    while (sent(p, id, k))
        ++k;
    return k;
}
static int is(const struct sent* s, const char* hex)
{
    char b[1200];
    unsigned i;
    if (!s || 2 * s->n >= sizeof(b))
        return 0;
    b[0] = 0;
    for (i = 0; i < s->n; ++i)
        sprintf(b + 2 * i, "%02x", s->p[i]);
    if (!strcmp(b, hex))
        return 1;
    printf("  got  %s\n  want %s\n", b, hex);
    return 0;
}
static int declares(const struct sent* s, unsigned msg)
{
    unsigned len = 0, i;
    const unsigned char* v = s ? prm_find(s->p, s->n, 6, &len) : 0;
    for (i = 0; v && i + 1 < len; i += 2)
        if (get16(v + i) == msg)
            return 1;
    return 0;
}

static void files(int probe, int list)
{
    unlink(TEST_DIR "queue-probe");
    unlink(TEST_DIR "song-list");
    unlink(QUEUE_FILE);
    unlink(QUEUE_SONG);
    unlink(QUEUE_RAW);
    if (probe)
        file_write(TEST_DIR "queue-probe", "", 0);
    if (list)
        file_write(TEST_DIR "song-list", "", 0);
}
/* QUEUE_FILE now: its header, its lines; "" when it is not there */
static char g_file[40000];
static const char* shown(void)
{
    static char head[100];
    const int n = file_read(QUEUE_FILE, g_file, sizeof(g_file) - 1);
    g_file[n > 0 ? n : 0] = 0;
    snprintf(head, sizeof(head), "%.*s", (int)strcspn(g_file, "\n"), g_file);
    return head;
}
static const char* row(unsigned k)
{
    static char b[300];
    const char* s = g_file;
    for (++k; k && (s = strchr(s, '\n')) != 0; --k)
        ++s;
    snprintf(b, sizeof(b), "%.*s", s ? (int)strcspn(s, "\n") : 0, s ? s : "");
    return b;
}
/* the header without the list's number (one goes up with every list) */
static const char* part(void)
{
    const char* h = shown();
    const char* s = strchr(h, ' ');
    return s ? s + 1 : "";
}

/* ---- cp_queue.h alone ---- */
struct seen { unsigned n; char last[4000]; unsigned last_n; };
static void see(void* ctx, unsigned k, const unsigned char* t, unsigned n)
{
    struct seen* s = (struct seen*)ctx;
    check("the songs in turn", k == s->n);
    ++s->n;
    s->last_n = n;
    snprintf(s->last, sizeof(s->last), "%.*s", (int)n, t ? (const char*)t : "");
}

static void read_lists(void)
{
    static const unsigned SIZES[] = {0, 1, 2, 200, 5000};
    struct q_list l;
    struct seen s;
    unsigned i, n;
    unsigned char* d;
    for (i = 0; i < sizeof(SIZES) / sizeof(SIZES[0]); ++i) {
        const struct queue q = {SIZES[i], 0, SIZES[i], 0, 0, 0, 0};
        char last[40];
        d = made_list(&q, &n);
        memset(&s, 0, sizeof(s));
        check("a list", q_list_read(d, n, &l, see, &s) == 0 && l.songs == SIZES[i] && l.titles == SIZES[i] &&
                            s.n == SIZES[i] && l.count == SIZES[i] && l.start_known && !l.start);
        snprintf(last, sizeof(last), "Song %u", SIZES[i] - 1);
        check("its last title", !SIZES[i] || !strcmp(s.last, last));
        free(d);
    }
    {
        const struct queue q = {40, 7, 30, 1, 0, 0, 0}, bare = {9, 0, 9, 0, 1, 0, 0}, nostart = {9, 0, 9, 0, 0, 1, 0};
        d = made_list(&q, &n);
        memset(&s, 0, sizeof(s));
        check("30 songs in one group", q_list_read(d, n, &l, see, &s) == 0 && l.songs == 30 && l.titles == 30 &&
                                           l.start == 7 && !strcmp(s.last, "Song 36"));
        for (i = 0; i < n; ++i)
            q_list_read(d, i, &l, 0, 0);   /* cut anywhere: no read past the end (run it with -fsanitize=address) */
        check("cut in a song: not understood", q_list_read(d, n - 1, &l, 0, 0) == -1);
        free(d);
        d = made_list(&bare, &n);
        check("songs without titles", q_list_read(d, n, &l, 0, 0) == 0 && l.songs == 9 && !l.titles);
        free(d);
        d = made_list(&nostart, &n);
        check("no first song named", q_list_read(d, n, &l, 0, 0) == 0 && l.songs == 9 && !l.start_known);
        free(d);
    }
    check("nothing", q_list_read((const unsigned char*)"", 0, &l, 0, 0) == 0 && !l.songs);
    check("not parameters", q_list_read((const unsigned char*)"\0\2\0\0\0\0", 6, &l, 0, 0) == -1);
    check("a parameter past the end", q_list_read((const unsigned char*)"\0\x40\0\2ab", 6, &l, 0, 0) == -1);
    check("an empty group is a song without a title",
          q_list_read((const unsigned char*)"\0\4\0\2", 4, &l, 0, 0) == 0 && l.songs == 1 && !l.titles);
}

static void read_files(void)
{
    static const unsigned char SETUP6[12] = {0x81, 4, 0, 0, 0, 0, 0, 0, 0, 6, 0, 6};
    unsigned char s[12];
    struct q_file f;
    unsigned r;
    const unsigned types = 1u << QT_ITEMS;
    memset(&f, 0, sizeof(f));
    check("a setup: start", q_file_in(&f, SETUP6, 12, types, 0, &r) == Q_BEGUN && r == QF_START);
    check("the first piece", q_file_in(&f, (const unsigned char*)"\x81\x80" "abc", 5, types, 1, &r) == Q_NOTHING && !r);
    check("another file's piece", q_file_in(&f, (const unsigned char*)"\x82\x40" "xyz", 5, types, 1, &r) == Q_NOTHING && !r);
    check("the last piece: success", q_file_in(&f, (const unsigned char*)"\x81\x40" "def", 5, types, 2, &r) == Q_DONE &&
                                         r == QF_SUCCESS && f.n == 6 && !memcmp(f.d, "abcdef", 6));
    check("a piece after the end", q_file_in(&f, (const unsigned char*)"\x81\x40" "def", 5, types, 2, &r) == Q_NOTHING && !r);
    q_file_in(&f, SETUP6, 12, types, 0, &r);
    check("in one piece", q_file_in(&f, (const unsigned char*)"\x81\xc0" "ghijkl", 8, types, 2, &r) == Q_DONE && f.n == 6 &&
                              !memcmp(f.d, "ghijkl", 6));
    q_file_in(&f, SETUP6, 12, types, 0, &r);
    check("too short: failure", q_file_in(&f, (const unsigned char*)"\x81\xc0" "ghij", 6, types, 2, &r) == Q_BAD && r == QF_FAILURE);
    q_file_in(&f, SETUP6, 12, types, 0, &r);
    check("too long: failure", q_file_in(&f, (const unsigned char*)"\x81\xc0" "ghijklm", 9, types, 2, &r) == Q_TOO_BIG && r == QF_FAILURE);
    q_file_in(&f, SETUP6, 12, types, 0, &r);
    check("ended by the iPhone", q_file_in(&f, (const unsigned char*)"\x81\x02", 2, types, 2, &r) == Q_ENDED && !r && !f.on);
    memcpy(s, SETUP6, 12);
    s[11] = 2;
    check("a cover: left alone", q_file_in(&f, s, 12, types, 0, &r) == Q_OTHER && !r);
    s[10] = 1;
    check("an unknown type", q_file_in(&f, s, 12, types, 0, &r) == Q_OTHER && !r);
    memcpy(s, SETUP6, 12);
    s[2] = 0xff;
    check("a size beyond everything: cancelled", q_file_in(&f, s, 12, types, 0, &r) == Q_TOO_BIG && r == QF_CANCEL && !f.on);
    memcpy(s, SETUP6, 12);
    s[9] = 0;
    q_file_in(&f, s, 12, types, 0, &r);
    check("an empty file", q_file_in(&f, (const unsigned char*)"\x81\xc0", 2, types, 0, &r) == Q_DONE && r == QF_SUCCESS && !f.n);
    q_file_in(&f, SETUP6, 12, types, 100, &r);
    check("half a file: not yet", !q_file_stalled(&f, 100 + Q_STALL_MS - 1));
    check("... then forgotten", q_file_stalled(&f, 100 + Q_STALL_MS) && !f.on && !q_file_stalled(&f, 1 << 30));
    check("a setup cut short", q_file_in(&f, SETUP6, 11, types, 0, &r) == Q_NOTHING && !r);
    check("one byte", q_file_in(&f, SETUP6, 1, types, 0, &r) == Q_NOTHING && !r);
    q_file_free(&f);
}

/* whatever comes: no crash, nothing outside the buffers (with -fsanitize=address,undefined) */
static void anything(void)
{
    const struct queue q = {40, 0, 40, 0, 0, 0, 0};
    unsigned n, i, r, seed = 1;
    unsigned char* d = made_list(&q, &n);
    unsigned char* m = (unsigned char*)malloc(n);
    struct q_list l;
    struct q_file f;
    memset(&f, 0, sizeof(f));
    for (i = 0; i < 20000; ++i) {
        unsigned k;
        memcpy(m, d, n);
        for (k = 0; k < 4; ++k) {
            seed = seed * 1103515245u + 12345u;
            m[(seed >> 8) % n] = (unsigned char)(seed >> 24);
        }
        q_list_read(m, n, &l, 0, 0);
        q_file_in(&f, m + (seed >> 8) % (n - 40), 2 + (seed >> 20) % 38, ~0u, i, &r);
    }
    check("20,000 broken lists and datagrams", 1);
    q_file_free(&f);
    free(m);
    free(d);
}

static void parts(void)
{
    unsigned first = 0, rows = 0, i;
    char s[100];
    q_part(5, 4, &first, &rows);
    check("a short list is there whole", first == 0 && rows == 5);
    rows = 0;
    q_part(5000, 2500, &first, &rows);
    check("a long one around the song", first == 2400 && rows == 200);
    q_part(5000, 2559, &first, &rows);
    check("it stays while the song is well inside", first == 2400);
    q_part(5000, 2560, &first, &rows);
    check("... and moves near its end", first == 2460 && rows == 200);
    q_part(5000, 4999, &first, &rows);
    check("the end", first == 4800 && rows == 200);
    q_part(5000, 0, &first, &rows);
    check("the beginning", first == 0 && rows == 200);
    for (i = 0; i < 5000; ++i) {
        q_part(5000, i, &first, &rows);
        if (i < first || i >= first + rows || first + rows > 5000)
            break;
    }
    check("the song is always in it", i == 5000);
    check("the whole queue: nothing to ask for", !q_centre(0, 25, 24, 25) && !q_centre(0, 25, 0, 25));
    check("near the end of a part", q_centre(100, 200, 260, 5000) && !q_centre(100, 200, 259, 5000));
    check("near its beginning", q_centre(100, 200, 139, 5000) && !q_centre(100, 200, 140, 5000));
    check("outside of it", q_centre(100, 200, 99, 5000) && q_centre(100, 200, 300, 5000));
    strcpy(s, "\xd0\x96\xd0\x96\xd0\x96");
    q_cut(s, 5);
    check("cut between two letters", !strcmp(s, "\xd0\x96\xd0\x96"));
    strcpy(s, "\xf0\x9f\x94\xa5");
    q_cut(s, 3);
    check("cut in the first character", !s[0]);
}

/* ---- the link ---- */
static const char PLAIN[] = "001800000004000100040004000400060004000c0004001a" "00180001000400000004000100040002000400030004" "0007";
static const char ASKED[] = "001400000004000100040004000400060004000c"
                            "00280001" "0004000000040001000400020004000300040007" "0004000e" "0004000f" "00080011000000c8"
                            "00100002" "00040000" "00040001" "0004000c";

static void off(void)
{
    const struct queue q = {3, 0, 3, 0, 0, 0, 0};
    struct phone* p = fresh(&q, 0);
    files(0, 0);
    p->until = 0;
    run(p, IAP2_WIRED, 300);
    check("off: one request, as before", count(p, 0x5000) == 1 && is(sent(p, 0x5000, 0), PLAIN));
    check("off: 5003 not declared", !declares(sent(p, 0x1d01, 0), 0x5003));
    check("off: no word of it", !strstr(g_said, "queue"));
}

static void unasked_file(struct phone* p, int step)
{
    if (!step)
        setup(p, 0x90, QT_ITEMS, 10);
}

static void probe(void)
{
    const struct queue q = {25, 0, 25, 0, 0, 0, "Secret %u"}, ids = {25, 0, 25, 0, 1, 0, "Secret %u"};
    struct phone* p = fresh(&q, 4);
    unsigned n;
    unsigned char* d = made_list(&q, &n);
    static unsigned char raw[60000];

    files(1, 0);
    run(p, IAP2_WIRED, 500);
    check("probe: asked as before, then once for the queue",
          count(p, 0x5000) == 2 && is(sent(p, 0x5000, 0), PLAIN) && is(sent(p, 0x5000, 1), ASKED));
    check("probe: the identification as before", !declares(sent(p, 0x1d01, 0), 0x5003) && count(p, 0x1d01) == 1);
    check("probe: start and success, nothing else", count(p, 1) == 2 && is(sent(p, 1, 0), "8101") && is(sent(p, 1, 1), "8105"));
    check("probe: never 5003", !count(p, 0x5003));
    check("probe: the file as it came", file_read(QUEUE_RAW, raw, sizeof(raw)) == (int)n && !memcmp(raw, d, n));
    check("probe: the log says what came", strstr(g_said, "file 129 announced: type 6") &&
                                               strstr(g_said, "count 25, first 0, 25 songs, 25 with a title\n") &&
                                               strstr(g_said, "song 5 of 25, app Music; its fields: 14=01 15=81 17=\n") &&
                                               strstr(g_said, "number:length): 0:4 1:4 2:"));
    check("probe: no title in the log", !strstr(g_said, "Secret"));
    check("probe: no list for the cluster", !shown()[0]);
    free(d);

    p = fresh(&ids, 0);   /* the ids only (type 3) */
    p->file_type = QT_IDS;
    run(p, IAP2_WIRED, 400);
    check("probe: ids only", strstr(g_said, "songs, their ids only") != 0 && is(sent(p, 1, 1), "8105"));

    p = fresh(&q, 0);   /* the request is not answered at all */
    p->silent = 1;
    run(p, IAP2_WIRED, 900);
    check("probe: no answer: the request as before again, once",
          count(p, 0x5000) == 3 && is(sent(p, 0x5000, 2), PLAIN) && strstr(g_said, "no answer in 0 s"));

    p = fresh(&q, 0);   /* nothing plays, no 5001 ever */
    p->mute = 1;
    p->step = unasked_file;
    run(p, IAP2_WIRED, 700);
    check("probe: an iPhone that says nothing is asked nothing more", count(p, 0x5000) == 1 && !count(p, 1));

    p = fresh(0, 0);   /* an app without a queue */
    run(p, IAP2_WIRED, 700);
    check("probe: no list: said so", count(p, 0x5000) == 2 && !count(p, 1) && strstr(g_said, "14=00"));

    p = fresh(&q, 0);   /* it announces a file and never sends it */
    p->file_type = 31;
    run(p, IAP2_WIRED, 700);
    check("probe: another type is left alone", !count(p, 1) && strstr(g_said, "type 31") && strstr(g_said, "left alone"));
}

static void choose(const char* what)
{
    file_write(QUEUE_SONG, what, (unsigned)strlen(what));
}

static unsigned g_rev;
static char g_heads[8][60];

static void choices(struct phone* p, int step)
{
    char b[60];
    if (step == 0) {
        snprintf(g_heads[0], sizeof(g_heads[0]), "%s", part());
        g_rev = (unsigned)atoi(shown());
        check("list: its titles", !strcmp(row(0), "Song 0") && !strcmp(row(24), "Song 24") && !row(25)[0]);
        snprintf(b, sizeof(b), "17 %u\n", g_rev);
        choose(b);
    } else if (step == 3) {
        check("list: song 18 chosen", count(p, 0x5003) == 1 && is(sent(p, 0x5003, 0), "0008000100000011"));
        check("list: the choice is taken away", access(QUEUE_SONG, F_OK) != 0);
        snprintf(b, sizeof(b), "18 %u\n", g_rev - 1);
        choose(b);
    } else if (step == 6) {
        snprintf(b, sizeof(b), "25 %u\n", g_rev);
        choose(b);
    } else if (step == 9)
        choose("rubbish");
    else if (step == 12) {
        check("list: another list's number, a song that is not there, rubbish: nothing sent", count(p, 0x5003) == 1);
        playing(p, "Song 17", 17, 25, -1, 0);
    } else if (step == 15)
        check("list: the next song: the file stays", (unsigned)atoi(shown()) == g_rev);
    else if (step == 16)
        playing(p, "Other song", 3, 9, -1, 0);   /* another queue: its index first, its list later */
    else if (step == 19) {
        check("list: another queue: the old list is gone at once", !shown()[0]);
        snprintf(b, sizeof(b), "3 %u\n", g_rev);
        choose(b);
    } else if (step == 22) {
        static const struct queue next = {9, 0, 9, 0, 0, 0, "Next %u"};
        check("list: ... and a choice from it is left", count(p, 0x5003) == 1);
        queue_out(p, &next, 3);
    } else if (step == 25) {
        check("list: the new queue's list, with its own number",
              !strcmp(part(), "0 9 9") && (unsigned)atoi(shown()) > g_rev && !strcmp(row(3), "Next 3"));
        playing(p, "Radio", 0, 0, 0, 0);   /* no list any more */
    } else if (step == 28)
        check("list: an app without one: gone", !shown()[0]);
}

static void end_state(struct phone* p, int step)
{
    (void)p;
    if (!step) {
        snprintf(g_heads[1], sizeof(g_heads[1]), "%s", part());
        shown();
    }
}

static void window(struct phone* p, int step)
{
    static const struct queue next = {5000, 2560, 200, 0, 0, 0, 0};
    if (step == 0) {
        snprintf(g_heads[2], sizeof(g_heads[2]), "%s", part());
        playing(p, "Song 2540", 2540, 5000, -1, 0);
    } else if (step == 3) {
        check("window: well inside: nothing asked", !count(p, 0x5003));
        playing(p, "Song 2660", 2660, 5000, -1, 0);
    } else if (step == 6) {
        check("window: near its end the next part is asked for, once",
              count(p, 0x5003) == 1 && is(sent(p, 0x5003, 0), "00080002ffffffff"));
        playing(p, "Song 2660", 2660, 5000, -1, 0);
    } else if (step == 9) {
        check("window: ... not again for the same song", count(p, 0x5003) == 1);
        queue_out(p, &next, 2660);
    } else if (step == 12)
        check("window: the next part", !strcmp(part(), "2560 5000 200") && !strcmp(row(100), "Song 2660"));
}

static void lists_(void)
{
    static const struct queue q = {25, 0, 25, 0, 0, 0, 0}, one = {1, 0, 1, 0, 0, 0, 0}, none = {0, 0, 0, 0, 0, 0, 0},
        all = {5000, 0, 5000, 0, 0, 0, 0}, part_ = {5000, 2500, 200, 0, 0, 0, 0},
        cyr = {300, 0, 300, 0, 0, 0,
               "%u \xd0\x9e\xd1\x87\xd0\xb5\xd0\xbd\xd1\x8c \xd0\xb4\xd0\xbb\xd0\xb8\xd0\xbd\xd0\xbd\xd0\xbe\xd0\xb5 "
               "\xd0\xbd\xd0\xb0\xd0\xb7\xd0\xb2\xd0\xb0\xd0\xbd\xd0\xb8\xd0\xb5 \xd0\xbf\xd0\xb5\xd1\x81\xd0\xbd\xd0\xb8 "
               "\xd0\xb1\xd0\xb5\xd0\xb7 \xd0\xba\xd0\xbe\xd0\xbd\xd1\x86\xd0\xb0 \xd0\xb8 \xd0\xba\xd1\x80\xd0\xb0\xd1\x8f"},
        bare = {25, 0, 25, 0, 1, 0, 0}, nostart = {25, 0, 25, 0, 0, 1, 0};
    static char big[3000];
    static struct queue lng = {300, 0, 300, 0, 0, 0, big};
    struct phone* p;
    unsigned i;
    int ok;

    files(0, 1);
    p = fresh(&q, 4);
    p->step = choices;
    run(p, IAP2_WIRED, 1200);
    check("list: 5003 declared, accepted at once", declares(sent(p, 0x1d01, 0), 0x5003) && count(p, 0x1d01) == 1);
    check("list: the file", !strcmp(g_heads[0], "0 25 25"));
    check("list: every step ran", p->steps > 28);
    check("list: no title in the log", !strstr(g_said, "Song ") && !strstr(g_said, "Next "));
    check("list: no raw file without the probe", access(QUEUE_RAW, F_OK) != 0);

    p = fresh(&one, 0);
    p->step = end_state;
    run(p, IAP2_WIRED, 400);
    check("a queue of one", !strcmp(g_heads[1], "0 1 1") && !strcmp(row(0), "Song 0"));
    check("the end of the session takes the file away", !shown()[0]);

    p = fresh(&none, 0);
    p->step = end_state;
    run(p, IAP2_WIRED, 400);
    check("an empty queue: no list", !g_heads[1][0] && count(p, 1) == 2);

    p = fresh(&all, 4990);   /* an iPhone that sends all of them */
    p->step = end_state;
    run(p, IAP2_WIRED, 1500);
    check("5,000 songs: the 200 around the one playing", !strcmp(g_heads[1], "4800 5000 200") && !strcmp(row(199), "Song 4999"));

    p = fresh(&part_, 2600);
    p->step = window;
    run(p, IAP2_WIRED, 900);
    check("window: the part the iPhone sent", !strcmp(g_heads[2], "2500 5000 200") && p->steps > 12);

    p = fresh(&cyr, 150);
    p->step = end_state;
    run(p, IAP2_WIRED, 500);
    check("Cyrillic titles", !strcmp(g_heads[1], "50 300 200"));
    for (ok = 1, i = 0; i < 200; ++i) {
        const char* s = row(i);
        const size_t n = strlen(s);
        ok = ok && n && n <= QUEUE_TITLE && !strncmp(s, title_of(&cyr, 50 + i), n) &&
             ((unsigned char)title_of(&cyr, 50 + i)[n] & 0xc0) != 0x80;
    }
    check("... cut between two letters, each its own", ok);
    check("... within what nbt_knob reads", strlen(g_file) < 16384);

    memset(big, 'x', 2000);
    strcpy(big + 2000, " %u");
    p = fresh(&lng, 0);
    p->step = end_state;
    run(p, IAP2_WIRED, 1500);
    check("titles of 2,000 characters", !strcmp(g_heads[1], "0 300 200") && strlen(row(9)) == QUEUE_TITLE && strlen(g_file) < 16384);

    p = fresh(&bare, 4);
    p->step = end_state;
    run(p, IAP2_WIRED, 400);
    check("no titles: no list", !g_heads[1][0]);
    p = fresh(&nostart, 4);
    p->step = end_state;
    run(p, IAP2_WIRED, 400);
    check("no first song named: no list", !g_heads[1][0]);

    p = fresh(&q, 4);   /* never answers */
    p->silent = 1;
    run(p, IAP2_WIRED, 900);
    check("list: no answer: as before again, no list", count(p, 0x5000) == 3 && is(sent(p, 0x5000, 2), PLAIN) && !shown()[0]);

    file_write(QUEUE_FILE, "1 0 1 1\nold\n", 12);   /* of a session that did not end well */
    choose("0 1");
    p = fresh(&q, 4);
    p->mute = 1;
    run(p, IAP2_WIRED, 200);
    check("an old file is taken away", !shown()[0] && access(QUEUE_SONG, F_OK) != 0 && !count(p, 0x5003));
}

static void refused(void)
{
    static const struct queue q = {25, 0, 25, 0, 0, 0, 0};
    static const unsigned char MSG[] = {0, 6, 0, 6, 0x50, 0x03};
    struct phone* p = fresh(&q, 4);
    const struct sent *a, *b;
    unsigned char* before;
    unsigned n;

    files(0, 0);
    run(p, IAP2_WIRED, 200);
    a = sent(p, 0x1d01, 0);
    before = (unsigned char*)malloc(a->n);
    memcpy(before, a->p, n = a->n);
    files(0, 1);
    p = fresh(&q, 4);
    p->rejects = 1;
    p->refused = MSG;
    p->refused_n = sizeof(MSG);
    run(p, IAP2_WIRED, 500);
    b = sent(p, 0x1d01, 1);
    check("5003 refused: the identification of before, byte for byte",
          count(p, 0x1d01) == 2 && b && b->n == n && !memcmp(b->p, before, n));
    check("... the phone's messages kept, no request for the queue, no list",
          declares(b, 0x4170) && count(p, 0x5000) == 1 && !shown()[0]);
    files(1, 1);
    p = fresh(&q, 4);
    p->rejects = 1;
    p->refused = MSG;
    p->refused_n = sizeof(MSG);
    run(p, IAP2_WIRED, 500);
    check("... the probe goes on", count(p, 0x5000) == 2 && strstr(g_said, "25 with a title"));
    free(before);
}

/* the review's cases: the old list must not stay while it may name other songs than a choice in it plays */
static void changed(struct phone* p, int step)
{
    char b[60];
    static const struct queue more = {26, 0, 26, 0, 0, 0, 0};
    if (step == 0) {
        g_rev = (unsigned)atoi(shown());
        check("changed: the list before", !strcmp(part(), "0 25 25"));
        playing(p, "Song 4", 4, 26, -1, 0);   /* a song put in after the one playing: its index and title stay */
    } else if (step == 3) {
        check("changed: one song more: the old list is gone", !shown()[0]);
        snprintf(b, sizeof(b), "5 %u\n", g_rev);
        choose(b);
    } else if (step == 6) {
        check("changed: ... a choice from it is left", !count(p, 0x5003) && access(QUEUE_SONG, F_OK) != 0);
        queue_out(p, &more, 4);
    } else if (step == 9) {
        check("changed: the new list", !strcmp(part(), "0 26 26"));
        g_rev = (unsigned)atoi(shown());
        setup(p, 0xf0, QT_ITEMS, 500);   /* the same length, other songs: announced ... */
    } else if (step == 12) {
        check("changed: a new list announced: the old one is gone", !shown()[0]);
        datagram(p, 0xf0, QF_CANCEL, 0, 0);   /* ... and never sent */
    } else if (step == 15) {
        playing(p, "Song 4", 4, 26, -1, 0);
    } else if (step == 18) {
        check("changed: ... also when it does not come", !shown()[0]);
        queue_out(p, &more, 4);
    } else if (step == 21) {
        check("changed: the next one counts again", !strcmp(part(), "0 26 26"));
        playing(p, "Song 4", 4, 26, 1, 0xf5);   /* named in an update before its file */
    } else if (step == 24)
        check("changed: another file named: the old list is gone", !shown()[0]);
}

/* the iPhone sends the ids and the titles, one within the other */
static void both_kinds(struct phone* p, int step)
{
    unsigned n;
    static const struct queue q = {25, 0, 25, 0, 0, 0, "Secret %u"};
    unsigned char* d;
    if (step)
        return;
    d = made_list(&q, &n);
    setup(p, 0xa1, QT_ITEMS, n);
    setup(p, 0xa2, QT_IDS, 16);
    datagram(p, 0xa1, QF_FIRST, d, 700);
    datagram(p, 0xa2, QF_FIRST | QF_LAST, (const unsigned char*)"0123456789abcdef", 16);
    datagram(p, 0xa1, QF_LAST, d + 700, n - 700);
    free(d);
}

static void reviewed(void)
{
    static const struct queue q = {25, 0, 25, 0, 0, 0, 0};
    struct phone* p;
    files(0, 1);
    p = fresh(&q, 4);
    p->step = changed;
    run(p, IAP2_WIRED, 1200);
    check("changed: every step ran", p->steps > 24);

    files(1, 0);
    p = fresh(0, 0);
    p->step = both_kinds;
    run(p, IAP2_WIRED, 500);
    check("probe: titles and ids at the same time", strstr(g_said, "25 songs, 25 with a title") &&
                                                        strstr(g_said, "16 bytes, 2 songs, their ids only") && count(p, 1) == 4);

    files(0, 1);   /* a list left by a session that did not end well */
    file_write(QUEUE_FILE, "1 0 1 1\nold\n", 12);
    p = fresh(&q, 4);
    p->silent = 1;
    run(p, IAP2_WIRED, 100);
    check("a list left over is taken away", !shown()[0]);
}

/* the place in the queue beside the title (nbt-cp-nowplaying's third line) */
static void title_only(struct phone* p, const char* title)
{
    unsigned char b[200], g[100];
    message(p, 0x5001, b, prm(b, 0, 0, g, prm_str(g, 0, 1, title)));
}
static void index_only(struct phone* p, unsigned index)
{
    unsigned char b[200], g[100];
    message(p, 0x5001, b, prm(b, 0, 1, g, prm_u32(g, 0, 2, index)));
}
static void places(struct phone* p, int step)
{
    if (step == 0) {
        check("place: as it comes", !strcmp(g_now, "Song 4\n\n4 25\n"));
        index_only(p, 5);
        title_only(p, "Song 5");
    } else if (step == 3) {
        check("place: the index just before the title", !strcmp(g_now, "Song 5\n\n5 25\n"));
        g_np.place_at -= 60000;
        title_only(p, "Song 6");
        index_only(p, 6);
    } else if (step == 6) {
        check("place: ... or just after it", !strcmp(g_now, "Song 6\n\n6 25\n"));
        g_np.place_at -= 60000;
        title_only(p, "Song 6");
    } else if (step == 9) {
        check("place: the same title again", !strcmp(g_now, "Song 6\n\n6 25\n"));
        title_only(p, "Podcast");   /* another app, without a queue */
    } else if (step == 12) {
        check("place: another title with none: not the old one", !strcmp(g_now, "Podcast\n\n-1 25\n"));
        index_only(p, 0);
    } else if (step == 15)
        check("place: known again", !strcmp(g_now, "Podcast\n\n0 25\n"));
}
/* without song-list the file is what it was before any of this: nobody shows the place, and the old one stays in it */
static void places_off(struct phone* p, int step)
{
    if (step == 0) {
        check("place, off: as it comes", !strcmp(g_now, "Song 4\n\n4 25\n"));
        g_np.place_at -= 60000;
        title_only(p, "Podcast");
    } else if (step == 3)
        check("place, off: another title leaves it", !strcmp(g_now, "Podcast\n\n4 25\n"));
}
static void place(void)
{
    static const struct queue q = {25, 0, 25, 0, 0, 0, 0};
    struct phone* p;
    files(0, 1);
    p = fresh(&q, 4);
    p->silent = 1;
    p->step = places;
    run(p, IAP2_WIRED, 600);
    check("place: every step ran", p->steps > 15);
    files(0, 0);
    p = fresh(&q, 4);
    p->silent = 1;
    p->step = places_off;
    run(p, IAP2_WIRED, 600);
    check("place, off: every step ran", p->steps > 3);
}

/* wireless: only the link that stays asks (as for the car's position) */
static void links(void)
{
    static const struct queue q = {25, 0, 25, 0, 0, 0, 0};
    struct phone* p = fresh(&q, 4);
    files(0, 1);
    g_opt.wireless_local = 1;
    run(p, IAP2_BLUETOOTH, 500);
    check("local wireless, Bluetooth: as before", count(p, 0x5000) == 1 && !declares(sent(p, 0x1d01, 0), 0x5003));
    p = fresh(&q, 4);
    p->step = end_state;
    run(p, IAP2_TUNNEL, 500);
    check("local wireless, the tunnel: the list", declares(sent(p, 0x1d01, 0), 0x5003) && !strcmp(g_heads[1], "0 25 25"));
    g_opt.wireless_local = 0;
    p = fresh(&q, 4);
    p->step = end_state;
    run(p, IAP2_BLUETOOTH, 700);
    check("bridge board, Bluetooth: the list", declares(sent(p, 0x1d01, 0), 0x5003) && !strcmp(g_heads[1], "0 25 25"));
}

int main(void)
{
    mkdir("/tmp/nbt-tests", 0755);
    mkdir(TEST_DIR, 0755);
    if (sizeof(PLAIN) < 2)
        return 2;
    read_lists();
    read_files();
    anything();
    parts();
    off();
    probe();
    lists_();
    refused();
    reviewed();
    place();
    links();
    files(0, 0);
    if (g_failed && getenv("LOG"))
        puts(g_said);
    printf("%d checks, %s\n", g_checks, g_failed ? "FAILED" : "all passed");
    return g_failed;
}
