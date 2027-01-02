/* nbt_carplay host test: who has the microphone bus during a call (cp_mic.c with cp_callshm.h's wants / mic_open).
 * SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu
 *
 *   gcc -std=gnu99 -O1 -Wall -Isrc/carplay src/carplay/test_mic_yield_host.c -lpthread -lrt -o test_mic_yield
 *   ./test_mic_yield        (exit 0 = every check passed)
 *
 * The bus gives its buffers to its first reader and to nobody else, also not once that one is gone (the strictest
 * reading of the car's router). natp is played by a thread that does what the shim does: wants, wait for mic_open to go,
 * open. Log 2026-12-31: a WhatsApp call answered, natp came 5.5 s later than the answer and got nothing.
 */
#include "cp_mic.c"
#include <stdarg.h>

static int g_failed, g_checks;
static void ok(const char* what, int yes)
{
    ++g_checks;
    if (!yes)
        g_failed = 1;
    printf("%s %s\n", yes ? "ok  " : "FAIL", what);
}

/* ---- what cp_mic.c uses ---- */
volatile int g_stop;
static struct callshm* g_call_mem;
static struct micshm* g_mem;
long long ms_now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}
void sleep_ms(unsigned ms) { usleep(ms * 1000); }
void say(const char* f, ...)
{
    va_list a;
    va_start(a, f);
    printf("       ");
    vprintf(f, a);
    printf("\n");
    va_end(a);
}
#ifndef OLD_MIC
void audio_mic_open(int on) { g_call_mem->mic_open = on ? 1 : 0; }
#define MIC_OPEN g_call_mem->mic_open
#define WANTS(m) (m)->wants
#else
#define MIC_OPEN 0
static uint32_t g_dummy;
#define WANTS(m) g_dummy
#endif
void flag_set(const char* p, const char* v) { (void)p; (void)v; }
void flag_clear(const char* p) { (void)p; }
const char* codec_name(int c) { (void)c; return "LPCM"; }
struct encoder* encoder_open(int r, int c) { (void)r; (void)c; return 0; }
int encoder_run(struct encoder* e, const short* p, unsigned f, unsigned char* o, unsigned m) { (void)e; (void)p; (void)f; (void)o; (void)m; return 0; }
void encoder_close(struct encoder* e) { (void)e; }
int net_udp(unsigned short p, unsigned short* b) { (void)p; (void)b; return 1; }
void net_close(int s) { (void)s; }
void put16(unsigned char* p, unsigned v) { p[0] = (unsigned char)(v >> 8); p[1] = (unsigned char)v; }
void put32(unsigned char* p, unsigned v) { put16(p, v >> 16); put16(p + 2, v & 0xffff); }
void put64le(unsigned char* p, unsigned long long v) { int i; for (i = 0; i < 8; ++i, v >>= 8) p[i] = (unsigned char)v; }
void nonce_counter(unsigned char n[12], unsigned long long c) { (void)n; (void)c; }
int aead_seal(const unsigned char k[32], const unsigned char n[12], const unsigned char* a, unsigned an, const unsigned char* in, unsigned len,
              unsigned char* out)
{ (void)k; (void)n; (void)a; (void)an; memcpy(out, in, len); return 0; }
int tel_mode(void) { return 0; }
int tel_mic_held(void) { return 0; }
int tel_uplink_read(unsigned* p, short* o, unsigned m, unsigned* r) { (void)p; (void)o; (void)m; (void)r; return -1; }

/* what the iPhone gets: by the last sample of each packet */
static volatile long long g_last_sent, g_gap;
static volatile int g_raw, g_up, g_zero;
int net_sendto(int s, const void* d, int n, const struct net_addr* to)
{
    const unsigned char* b = (const unsigned char*)d + n - 24 - 2;
    const int v = (short)((b[0] << 8) | b[1]);
    const long long now = ms_now();
    (void)s; (void)to;
    if (g_last_sent && now - g_last_sent > g_gap)
        g_gap = now - g_last_sent;
    g_last_sent = now;
    if (v == 4000) ++g_raw; else if (v == 5000) ++g_up; else ++g_zero;
    return n;
}

/* ---- the bus ---- */
static pthread_mutex_t g_bus = PTHREAD_MUTEX_INITIALIZER;
static int g_handles[64], g_n, g_open, g_reader;   /* g_reader: the handle that gets the buffers */
int bus_open(void** h, const struct a2i_config* c)
{
    (void)c;
    pthread_mutex_lock(&g_bus);
    *h = &g_handles[++g_n];
    if (!g_open++)
        g_reader = g_n;
    pthread_mutex_unlock(&g_bus);
    return 0;
}
static int bus_close(void** h)
{
    pthread_mutex_lock(&g_bus);
    --g_open;
    if (*h == &g_handles[g_reader])
        g_reader = 0;
    *h = 0;
    pthread_mutex_unlock(&g_bus);
    return 0;
}
static int bus_nop(void* h) { (void)h; return 0; }
static int bus_notification(void* h)   /* 256 frames at 22050 Hz each, by the clock (usleep may be coarse) */
{
    static void* of;
    static long long t0, given;
    if (h != &g_handles[g_reader]) {
        usleep(200000);
        return 1;
    }
    if (of != h) {
        of = h;
        t0 = ms_now();
        given = 0;
    }
    while ((ms_now() - t0) * 22050 / 1000 < (given + 1) * 256)
        usleep(1000);
    ++given;
    return 0;
}
static int bus_buffer(void* h, void** b, size_t* n)
{
    static short s[1024];
    int i;
    (void)h;
    for (i = 0; i < 1024; ++i)
        s[i] = 1000;
    *b = s;
    *n = sizeof(s);
    return 0;
}
int a2i_load(struct a2i* a)
{
    memset(a, 0, sizeof(*a));
    a->open = bus_open; a->close = bus_close; a->start = a->stop = bus_nop;
    a->notification = bus_notification; a->buffer = bus_buffer;
    return 0;
}

/* ---- natp with the shim ---- */
struct natp { int come, stay, mute; volatile int reader; volatile long long waited; };
#ifdef WITH_SHIM
int A2I_Client_Open(void** h, const struct a2i_config* c);
#endif
static void* natp_thread(void* arg)
{
    struct natp* n = (struct natp*)arg;
    void* h = 0;
    long long t0, up = 0;
    usleep((unsigned)n->come * 1000);
    t0 = ms_now();
#ifdef WITH_SHIM
    {
        struct a2i_config c;
        memset(&c, 0, sizeof(c));
        c.direction = 1;
        c.endpoint = "/output_multich_0";
        A2I_Client_Open(&h, &c);
    }
#else
    ++WANTS(g_mem);
    while (MIC_OPEN && ms_now() - t0 < MIC_YIELD_MS)
        usleep(5000);
    bus_open(&h, 0);
#endif
    n->waited = ms_now() - t0;
    n->reader = h == &g_handles[g_reader];
    t0 = ms_now();
    while (ms_now() - t0 < n->stay) {
        const long long due = (ms_now() - t0) * 44100 / 1000;
        usleep(5000);
        if (!n->reader || n->mute)
            continue;
        g_mem->rate = 22050;
        g_mem->channels = 4;
        g_mem->stamp_ms = (uint32_t)ms_now();   /* its capture; what it holds is not looked at once the uplink comes */
        g_mem->up_rate = 44100;
        for (; up < due; ++up)
            g_mem->up_ring[g_mem->up_wpos++ & (UPSHM_FRAMES - 1)] = 5000;
        g_mem->up_stamp_ms = (uint32_t)ms_now();
    }
    bus_close(&h);
    return 0;
}

static void run(const char* what, struct natp* n, int call, int ms)
{
    static const unsigned char key[32];
    struct net_addr to;
    pthread_t t;
    memset(&to, 0, sizeof(to));
    printf("\n%s\n", what);
    g_last_sent = g_gap = 0;
    g_raw = g_up = g_zero = 0;
    if (n)
        pthread_create(&t, 0, natp_thread, n);
    mic_start(&to, key, CODEC_LPCM, 16000, 1, 100, 320, call);
    usleep((unsigned)ms * 1000);
    mic_stop();
    if (n)
        pthread_join(t, 0);
    printf("       raw %d, natp's uplink %d, silence or mixed %d packets, longest gap %lld ms, natp waited %lld ms\n", g_raw, g_up,
           g_zero, (long long)g_gap, n ? (long long)n->waited : 0);
    g_mem->up_stamp_ms -= 1000;   /* stale for the next one */
    g_mem->stamp_ms -= 1000;
}

static void* memory(const char* name, size_t n)
{
    const int fd = shm_open(name, O_RDWR | O_CREAT, 0666);
    void* p = fd >= 0 && !ftruncate(fd, (off_t)n) ? mmap(0, n, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0) : MAP_FAILED;
    if (p == MAP_FAILED) {
        printf("no shared memory\n");
        exit(2);
    }
    close(fd);
    memset(p, 0, n);
    return p;
}

int main(void)
{
    setvbuf(stdout, 0, _IONBF, 0);
    g_mem = (struct micshm*)memory(MICSHM_NAME, sizeof(struct micshm));
    g_call_mem = (struct callshm*)memory(CALLSHM_NAME, sizeof(struct callshm));
    g_call_mem->frames = CALLSHM_FRAMES;
    g_call_mem->magic = CALLSHM_MAGIC;
    g_mem->version = 2;
    g_mem->magic = MICSHM_MAGIC;
    g_mem->up_stamp_ms = g_mem->stamp_ms = (uint32_t)ms_now() - 5000;
    {
        struct natp n = {300, 3000, 0, 0, 0};
        run("natp first (a call dialled from CarPlay)", &n, 1, 2500);
        ok("natp gets the bus", n.reader);
        ok("the iPhone gets its uplink", g_up > 80 && g_raw == 0);
        ok("without a gap", g_gap < 120);
    }
    {
        struct natp n = {3500, 3000, 0, 0, 0};
        run("natp late (the answered WhatsApp call of the log)", &n, 1, 6000);
        ok("the raw microphone until then", g_raw > 70);
        ok("natp gets the bus", n.reader);
        ok("the iPhone gets its uplink for the rest of the call", g_up > 90);
        ok("natp waited no longer than allowed", n.waited < MIC_YIELD_MS);
        ok("without a gap", g_gap < 120);
    }
    {
        struct natp n = {2200, 4000, 1, 0, 0};
        run("natp opens it and sends nothing", &n, 1, 5500);
        ok("ours is open again", g_n >= 3 && MIC_OPEN == 0);
        ok("the stream to the iPhone goes on", g_gap < 1000);
    }
    {
        struct natp n = {2000, 1000, 0, 0, 0};
        run("natp late and gone again before the call ends", &n, 1, 6500);
        ok("its uplink while it is there", g_up > 40);
        ok("ours again after it", g_raw > 90);   /* 0.5 s before it, 1.7 s after it */
        ok("the stream goes on", g_gap < 400);
    }
    run("no natp at all", 0, 1, 3500);
    ok("the raw microphone after 1.5 s", g_raw > 80 && g_up == 0);
    {
        struct natp n = {1500, 500, 0, 0, 0};
        run("Siri, not a call: nothing changes", &n, 0, 3000);
        ok("natp does not wait", n.waited < 50);
        ok("ours stays open", g_raw > 90);
    }
    printf("\n%d checks, %s\n", g_checks, g_failed ? "FAILED" : "all passed");
    shm_unlink(MICSHM_NAME);
    shm_unlink(CALLSHM_NAME);
    return g_failed;
}