/* nbt_carplay host test: the CarPlay USB start, the end of a session and the teardown, through the public API of
 * cp_usb.c (usb_open, usb_xfer, usb_gone, usb_close, struct usb) and nbt_carplay.c's own main.
 * SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 the NBT Android Auto contributors
 *
 * nbt_carplay.c is compiled as nbt_carplay_main. Everything it calls outside the USB layer is stubbed below (the wifi
 * link, mDNS, the location feed, the web page, the Bluetooth link, the pairing key files, the AirPlay receiver ...).
 * The USB stack is test_host/fake_usbdi.c on top of test_usb_stub/sys/usbdi.h, not the QNX stack; what it assumes is
 * listed in the fake.
 *
 * Only the public interface of cp_usb.c is used, so the same file builds against the unpatched sources and against
 * the patched ones. Where the unpatched code does not meet a scenario, it fails by behaviour (a leaked connection, a
 * wait that runs on past the SIGTERM, a worker thread not joined), not by a compile error. Each scenario says what it
 * is: "regression" (passes on both) or the fix whose defect it shows (3 to 7; the unpatched code fails it).
 *
 * Every scenario runs in a child process (own statics, own SIGTERM, own alarm); the children run in parallel.
 * LIFECYCLE_ONLY=text runs the scenarios whose name contains text. LIFECYCLE_VERBOSE=1 prints the log lines of the
 * code under test to stderr. Runtime: about 10 s (the waits of cp_usb.c: 1 s, 2 s and 6 s on the failing paths).
 *
 * Build and run (from the repository root; WSL or Linux, gcc 13; MBEDTLS = an Mbed TLS 3.6.7 tree, for psa/crypto.h
 * of nbt_carplay.c; 32-bit: the same tree built with -m32, and -m32 everywhere; for the sanitizer runs add
 * -fsanitize=address,undefined or -fsanitize=thread to CF and to the link line):
 *   CF="-std=gnu99 -Wall -Wextra -O1 -g -pthread"
 *   INC="-Isrc/carplay/test_usb_stub -Isrc/carplay -I$MBEDTLS/include"
 *   gcc $CF $INC -c src/carplay/nbt_carplay.c -Dmain=nbt_carplay_main -o nbt_carplay.o
 *   gcc $CF $INC -c src/carplay/cp_usb.c -o cp_usb.o
 *   gcc $CF $INC -c src/carplay/test_host/fake_usbdi.c -o fake_usbdi.o
 *   gcc $CF $INC -c src/carplay/test_host/cp_clock_stub.c -o cp_clock_stub.o
 *   gcc $CF $INC -c src/carplay/test_usb_lifecycle_host.c -o lifecycle.o
 *   gcc $CF -o test_usb_lifecycle lifecycle.o nbt_carplay.o cp_usb.o fake_usbdi.o cp_clock_stub.o \
 *       -Wl,--wrap=pthread_create -Wl,--wrap=pthread_join -Wl,--wrap=fopen
 *   ./test_usb_lifecycle
 * (-Wl,--wrap applies to every reference of the link: the wrapper of pthread_create only fails a creation while a
 * scenario has armed it, and then only the N-th one counted from the arming; the one of pthread_join counts the
 * joins; the one of fopen only answers for nbt_keygen's pid file.)
 */
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include "psa/crypto.h"
#include "cp.h"
#include "cp_lockdown.h"
#include "cp_mdns.h"
#include "cp_usb.h"
#include "cp_web.h"
#include "nbt_keygen.h"
#include <sys/usbdi.h>

#define APPLE 0x05ac
#define BRIDGE 0x1d6b         /* the bridge board's gadget, 1d6b:0104 */
#define BRIDGE_PRODUCT 0x0104
#define BAR_CONNECT 0         /* the fake signals it at every usbd_connect */
#define BAR_SESSION 1         /* the iap2 stub: the session is running */
#define BAR_READERS 2         /* LC-18: a reader is running */
#define BAR_SELECT 3          /* the configuration change is made: the wait for the new interfaces starts */
#define BAR_NCM 4             /* ncm_start was called: the USB part is up */
#define BAR_KEYS 5            /* nbt_keygen's pid file was asked for: wait_for_keys is waiting */
#define STOP_MS 1000          /* a SIGTERM ends a start or a session within this (the waits it skips are 1 s to 6 s) */

enum { FK_OK, FK_NEVER, FK_ERR };   /* the fake's modes (test_host/fake_usbdi.c) */

void fk_reset(void);
void fk_set_round(unsigned round, const usbd_device_instance_t* insts, unsigned n);
void fk_set_removals_after_round0(const usbd_device_instance_t* insts, unsigned n);
void fk_set_select(unsigned index, const usbd_device_instance_t* insts, unsigned n);
void fk_set_post_carplay(const usbd_device_instance_t* insts, unsigned n);
void fk_set_carplay_on(int on);
void fk_set_mode(int in, int mode);
void fk_set_abort(int mode, int rc, unsigned delay_ms);
void fk_set_sync_delay(unsigned ms);
void fk_set_sync_hook(void (*fn)(void*), void* arg);
void fk_set_select_hook(void (*fn)(void*), void* arg);
void fk_set_attach_hook(void (*fn)(void*, const usbd_device_instance_t*), void* arg);
void fk_set_remove_on_select(int on);
void fk_set_packet(unsigned packet);
void fk_set_connect_fail(unsigned call);
unsigned fk_pipe_last_len(struct usbd_pipe* p);
void fk_remove_instance(const usbd_device_instance_t* inst);
void fk_barrier_signal(unsigned id);
int fk_barrier_wait(unsigned id, unsigned ms);
unsigned fk_connects(void);
unsigned fk_disconnects(void);
unsigned fk_aborts(void);
unsigned fk_pending_at_disconnect(void);
unsigned fk_io_after_disconnect(void);
unsigned fk_attach_count(void);
usbd_device_instance_t fk_attach_get(unsigned i);
void fk_mark_after_return(void);
unsigned fk_calls_after_mark(void);

int nbt_carplay_main(int argc, char** argv);

/* ---- stubs: the log (cp_util.c), time and random numbers ---- */

static int g_verbose;

void say(const char* fmt, ...)
{
    char line[512];
    va_list ap;
    if (!g_verbose)
        return;
    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    fprintf(stderr, "    | %s\n", line);
}

long long ms_now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

void sleep_ms(unsigned ms)
{
    usleep(ms * 1000);
}

void hexdump(const char* what, const void* b, unsigned n)
{
    (void)what;
    (void)b;
    (void)n;
}

void cp_random(void* out, size_t n)
{
    memset(out, 0x5a, n);
}

int cp_random_init(void)
{
    return 0;
}

psa_status_t psa_crypto_init(void)
{
    return PSA_SUCCESS;
}

unsigned get16le(const unsigned char* p)
{
    return (unsigned)p[0] | ((unsigned)p[1] << 8);
}

unsigned get32le(const unsigned char* p)
{
    return (unsigned)p[0] | ((unsigned)p[1] << 8) | ((unsigned)p[2] << 16) | ((unsigned)p[3] << 24);
}

void put32le(unsigned char* p, unsigned v)
{
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
    p[2] = (unsigned char)(v >> 16);
    p[3] = (unsigned char)(v >> 24);
}

/* ---- the stop and the stage hooks of the scenarios ---- */

static pthread_mutex_t g_tm = PTHREAD_MUTEX_INITIALIZER;
static int g_term_set;
static long long g_term_ms;

/* the moment the SIGTERM was sent (the first one): the scenarios measure from it */
static void term_mark(void)
{
    pthread_mutex_lock(&g_tm);
    if (!g_term_set) {
        g_term_set = 1;
        g_term_ms = ms_now();
    }
    pthread_mutex_unlock(&g_tm);
}

static long long term_ms_since(void)
{
    long long t = 0;
    int set;
    pthread_mutex_lock(&g_tm);
    set = g_term_set;
    t = g_term_ms;
    pthread_mutex_unlock(&g_tm);
    return set ? ms_now() - t : -1;
}

static void raise_term(void)
{
    term_mark();
    raise(SIGTERM);   /* the program's own handler (stopped) sets g_stop on this thread, before raise returns */
}

static int g_step_raise;      /* cp_step(rank): SIGTERM raised on the stage's own thread */

void cp_step(int rank, const char* fmt, ...)
{
    char line[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    if (g_verbose)
        fprintf(stderr, "    | step %d: %s\n", rank, line);
    if (rank == g_step_raise)
        raise_term();
}

static void hook_attach_any(void* arg, const usbd_device_instance_t* inst)
{
    (void)arg;
    (void)inst;
    raise_term();
}

static void hook_attach_mux(void* arg, const usbd_device_instance_t* inst)
{
    (void)arg;
    if (inst->iface == 1)
        raise_term();   /* the multiplexor's interface is attached: the NCM data interface is awaited next */
}

static void hook_sync(void* arg)
{
    (void)arg;
    raise_term();       /* the first NCM class request is under way */
}

static void hook_select_term(void* arg)
{
    (void)arg;
    raise_term();       /* the configuration was selected; the wait for its interfaces has not begun */
}

static void hook_select(void* arg)
{
    (void)arg;
    /* the configuration is selected: the wait for the new interfaces starts after this */
    fk_barrier_signal(BAR_SELECT);
}

/* SIGTERM once barrier `id` is signalled (the scenario's own thread waits for it: no sleep) */
static void* signal_after(void* a)
{
    const unsigned id = (unsigned)(uintptr_t)a;
    if (fk_barrier_wait(id, 5000)) {
        term_mark();
        kill(getpid(), SIGTERM);
    }
    return 0;
}

static void signal_when(unsigned id)
{
    pthread_t t;
    if (pthread_create(&t, 0, signal_after, (void*)(uintptr_t)id) == 0)
        pthread_detach(t);
}

/* the thread creations of nbt_carplay_main: armed by a scenario, the N-th creation from then on fails with EAGAIN */
static int g_wrap_on, g_wrap_count, g_wrap_fail_at;

int __real_pthread_create(pthread_t* t, const pthread_attr_t* attr, void* (*fn)(void*), void* arg);

int __wrap_pthread_create(pthread_t* t, const pthread_attr_t* attr, void* (*fn)(void*), void* arg)
{
    if (g_wrap_on && ++g_wrap_count == g_wrap_fail_at)
        return EAGAIN;
    return __real_pthread_create(t, attr, fn, arg);
}

static void arm_wrap(int fail_at)
{
    g_wrap_on = 1;
    g_wrap_count = 0;
    g_wrap_fail_at = fail_at;
}

/* the joins of nbt_carplay_main (and how many of them came before the first disconnect: the workers must be joined
 * after
 * usb_close) */
static pthread_mutex_t g_jm = PTHREAD_MUTEX_INITIALIZER;
static unsigned g_joins, g_joins_before_close;

unsigned fk_disconnects(void);
int __real_pthread_join(pthread_t t, void** ret);

int __wrap_pthread_join(pthread_t t, void** ret)
{
    pthread_mutex_lock(&g_jm);
    ++g_joins;
    if (fk_disconnects() == 0)
        ++g_joins_before_close;
    pthread_mutex_unlock(&g_jm);
    return __real_pthread_join(t, ret);
}

/* nbt_keygen's pid file: present (our own pid) while a scenario says the key generator runs, and asking for it is the
 * signal that wait_for_keys is waiting */
static int g_keys_running;

FILE* __real_fopen(const char* path, const char* mode);

FILE* __wrap_fopen(const char* path, const char* mode)
{
    static __thread char pid[16];
    if (!strcmp(path, KEYGEN_PID)) {
        if (!g_keys_running)
            return 0;
        fk_barrier_signal(BAR_KEYS);
        snprintf(pid, sizeof(pid), "%d", (int)getpid());
        return fmemopen(pid, strlen(pid), "r");
    }
    return __real_fopen(path, mode);
}

/* ---- stubs for what nbt_carplay.c calls outside the USB layer (never reached on the USB paths of these scenarios
 * unless noted) ---- */

static int g_ncm_start_rc;
static int g_airplay_rc;
static int g_acp_rc;           /* acp_open: the chip answers (0) or not (-1) */
static int g_carkit_pending;   /* carkit_connect leaves a read on the multiplexor with the stack */
static int g_sessions;        /* airplay_sessions(): 1 once an AirPlay session was seen */
static const char* g_relay_script;   /* the bridge board's relay: what its net_recv returns */
static size_t g_relay_pos;

int acp_open(void) { return g_acp_rc; }
int airplay_identity(void) { return 0; }
void airplay_night_poll(void) {}
void audio_gain_poll(void) {}
int airplay_open(void) { return 0; }
int airplay_active(void) { return 0; }
int airplay_sessions(void) { return g_sessions; }
unsigned long long airplay_features(void) { return 0; }
const char* airplay_pairing_id(void) { return "x"; }
const char* airplay_public_hex(void) { return "00"; }
void airplay_wireless(const struct iap2_carplay* cp) { (void)cp; }
int airplay_start(unsigned short port)
{
    (void)port;
    return g_airplay_rc;
}
long long screen_last_message(void) { return 0; }
void ncm_pcap(const char* path) { (void)path; }
int net_init(void) { return 0; }
int ncm_start(const unsigned char mac[6], ncm_send_fn send, void* ctx)
{
    (void)mac;
    (void)send;
    (void)ctx;
    fk_barrier_signal(BAR_NCM);
    return g_ncm_start_rc;
}
void ncm_input(const unsigned char* data, unsigned n) { (void)data; (void)n; }
void ncm_counts(unsigned long long* in, unsigned long long* out)
{
    *in = 0;
    *out = 0;
}
const char* ncm_address(void) { return "fe80::1"; }
int audio_start(void) { return 0; }
void audio_stop(void) {}
void input_start(void) {}
void tel_init(void) {}
void tel_start(void) {}
void tel_stop(void) {}
void location_start(void) {}
void location_end(void) {}
void location_poll(void) {}
void mdns_stop(void) {}
int mdns_start(const struct mdns_info* m) { (void)m; return 0; }
void web_start(void) {}
int bt_open(void) { return -1; }
void bt_close(void) {}
int bt_write(void* ctx, const unsigned char* b, unsigned n) { (void)ctx; (void)b; (void)n; return -1; }
int bt_read(void* ctx, unsigned char* b, unsigned n, unsigned ms) { (void)ctx; (void)b; (void)n; (void)ms; return -1; }
/* not known: no wireless offer, no car address */
int bt_head_unit_address(unsigned char m[6]) { (void)m; return -1; }
int file_read(const char* path, void* buf, unsigned size) { (void)path; (void)buf; (void)size; return -1; }
void flag_set(const char* path, const char* text) { (void)path; (void)text; }
void flag_clear(const char* path) { (void)path; }
int wifi_link_start(void) { return 0; }
int wifi_link_wait(struct wl_up* up, int timeout_ms) { (void)up; (void)timeout_ms; return -1; }
unsigned wifi_link_downs(void) { return 0; }
const char* wifi_link_address(void) { return "192.168.105.1"; }
long long wifi_link_heard_ms(void) { return 0; }
void wifi_link_hang_up(void) {}
void wifi_link_hang_up_old(void) {}
void carkit_close(void) {}
int stream_write(struct stream* s, const unsigned char* b, unsigned n)
{
    (void)s;
    (void)b;
    (void)n;
    return -1;
}
int stream_read_some(struct stream* s, unsigned char* b, unsigned n, unsigned ms)
{
    (void)s;
    (void)b;
    (void)n;
    (void)ms;
    return -1;
}

/* the lockdown and the multiplexor: the carkit connection is not set up here; a read may be left with the stack */
int carkit_connect(struct usb* u, struct stream** out)
{
    unsigned char b[64];
    unsigned actual = 0;
    *out = 0;
    if (g_carkit_pending)
        usb_xfer(&u->mux_in, b, sizeof(b), 20, &actual);
    return 0;
}

/* the iAP2 session: it runs until the program ends (wired and the relay's Bluetooth link alike) */
int iap2_run(const struct iap2_io* io, const struct iap2_carplay* cp, int mode)
{
    (void)io;
    (void)cp;
    (void)mode;
    fk_barrier_signal(BAR_SESSION);
    while (!g_stop && !usb_gone())
        usleep(10000);
    return 0;
}

/* the bridge board's relay (wireless): a scripted TCP connection */
int net_tcp_listen(unsigned short port, unsigned short* bound)
{
    *bound = port;
    return 3;
}

int net_accept(int s, struct net_addr* peer, int timeout_ms)
{
    (void)s;
    (void)peer;
    (void)timeout_ms;
    return 4;
}

int net_recv(int s, void* b, int n, int timeout_ms)
{
    size_t left, k;
    (void)s;
    (void)timeout_ms;
    if (!g_relay_script || n <= 0)
        return -1;
    left = strlen(g_relay_script) - g_relay_pos;
    k = left < (size_t)n ? left : (size_t)n;
    memcpy(b, g_relay_script + g_relay_pos, k);
    g_relay_pos += k;
    return (int)k;   /* 0 once the script is used up: the relay has ended */
}

int net_send(int s, const void* b, int n)
{
    (void)s;
    (void)b;
    (void)n;
    return 0;
}

void net_close(int s) { (void)s; }

const char* net_text(const struct net_addr* a, char* buf, unsigned size)
{
    (void)a;
    (void)size;
    return buf;
}

/* ---- the configurations the fake reports ---- */

static usbd_device_instance_t mk(unsigned cfg, unsigned ifc, unsigned devno, unsigned path)
{
    usbd_device_instance_t i;
    memset(&i, 0, sizeof(i));
    i.ident.vendor = APPLE;
    i.ident.device = 0x12a8;
    i.devno = devno;
    i.path = path;
    i.config = cfg;
    i.iface = ifc;
    return i;
}

static usbd_device_instance_t mk_bridge(unsigned cfg, unsigned ifc, unsigned devno, unsigned path)
{
    usbd_device_instance_t i = mk(cfg, ifc, devno, path);
    i.ident.vendor = BRIDGE;
    i.ident.device = BRIDGE_PRODUCT;
    return i;
}

/* configuration 6: multiplexor (1), NCM control (3), NCM data (4); no_mux / no_ncm_data: not reported (the stack
 * did not report that interface) */
static unsigned cfg6_list(usbd_device_instance_t* o, unsigned devno, unsigned path, int no_mux, int no_ncm_data)
{
    unsigned k, n = 0;
    for (k = 0; k < 5; ++k) {
        if ((no_mux && k == 1) || (no_ncm_data && k == 4))
            continue;
        o[n++] = mk(6, k, devno, path);
    }
    return n;
}

/* the iPhone plugged in with its CarPlay configuration selected: usb_open reaches the stages in about 3 s */
static void setup_configured(int no_mux, int no_ncm_data)
{
    usbd_device_instance_t l[5];
    unsigned n;
    fk_reset();
    fk_set_carplay_on(1);
    n = cfg6_list(l, 2, 1, no_mux, no_ncm_data);
    fk_set_round(0, l, n);
    fk_set_mode(1, FK_NEVER);   /* nothing comes in from the iPhone: the reads stay with the stack */
}

/* ---- harness ---- */

static const char* g_name = "";
static int g_pass, g_fail;

#define CHECK(c)                                                                             \
    do {                                                                                     \
        if (c)                                                                               \
            ++g_pass;                                                                        \
        else {                                                                               \
            ++g_fail;                                                                        \
            fprintf(stderr, "  FAIL [%s] line %d: %s\n", g_name, __LINE__, #c);             \
        }                                                                                    \
    } while (0)

static void check_closed(void)
{
    CHECK(fk_disconnects() >= 1);                /* the connection was closed */
    CHECK(fk_connects() == fk_disconnects());    /* every connection made was closed, once: a double disconnect shows */
    CHECK(fk_pending_at_disconnect() == 0);  /* no transfer was left with the stack at the disconnect */
    CHECK(fk_io_after_disconnect() == 0);    /* nothing was handed to the stack after it */
}

/* nbt_carplay_main with the given arguments; returns the ms from the SIGTERM to its return (-1: none was sent). The
 * worker threads are checked afterwards: nothing may call into the fake once main has returned. */
static long long run_args(int argc, char** argv, int* rc)
{
    long long t;
    *rc = nbt_carplay_main(argc, argv);
    t = term_ms_since();
    fk_mark_after_return();
    usleep(300000);   /* the worker threads have seen the stop by now */
    CHECK(fk_calls_after_mark() == 0);
    return t;
}

static long long run_main(int wireless, int* rc)
{
    char* plain[] = {(char*)"nbt_carplay", (char*)"--state", (char*)".", 0};
    char* wl[] = {(char*)"nbt_carplay", (char*)"--wireless", (char*)"--state", (char*)".", 0};
    return run_args(wireless ? 4 : 3, wireless ? wl : plain, rc);
}

/* the NCM reader and the notification thread were joined, and after the connection was closed */
static void check_joined(void)
{
    CHECK(g_joins == 2);
    CHECK(g_joins_before_close == 0);
}

/* ---- scenarios: the start of the session ---- */

/* SIGTERM as the wait for an iPhone starts (nothing is reported): the wait ends at once and the connection is closed */
static void sc_stop_while_waiting_for_iphone(void)
{
    int rc;
    long long t;
    fk_reset();
    signal_when(BAR_CONNECT);
    t = run_main(0, &rc);
    CHECK(rc == 1);
    CHECK(t >= 0 && t < STOP_MS);
    check_closed();   /* fix 7: a failed start leaves the connection open on the baseline */
}

/* SIGTERM at the start of the settle (2 s without insertions): the settle ends at once, the open is abandoned, closed
 * */
static void sc_stop_at_settle(void)
{
    int rc;
    long long t;
    setup_configured(0, 0);
    g_step_raise = STEP_USB_MODE;
    t = run_main(0, &rc);
    CHECK(rc == 1);
    CHECK(t >= 0 && t < STOP_MS);   /* the baseline's settle does stop too: the close is what differs */
    check_closed();   /* fix 7 */
}

/* SIGTERM while the stack does not report the multiplexor interface (the wait for it is 6 s): fix 6 */
static void sc_stop_during_mux_wait(void)
{
    int rc;
    long long t;
    setup_configured(1, 0);
    fk_set_attach_hook(hook_attach_any, 0);   /* the first attach (the PTP interface) is the stage's start */
    t = run_main(0, &rc);
    CHECK(rc == 1);
    CHECK(t >= 0 && t < STOP_MS);   /* fix 6: the baseline's multiplexor loop does not look at the stop */
    check_closed();                 /* fix 7 */
}

/* SIGTERM while the NCM data interface is awaited (the multiplexor is open): fix 6 */
static void sc_stop_during_ncm_data_wait(void)
{
    int rc;
    long long t;
    setup_configured(0, 1);
    fk_set_attach_hook(hook_attach_mux, 0);
    t = run_main(0, &rc);
    CHECK(rc == 1);
    CHECK(t >= 0 && t < STOP_MS);   /* fix 6 */
    check_closed();                 /* fix 7: the multiplexor's pipes were open */
}

/* SIGTERM during the first NCM class request (the iPhone answers each one after 1 s): fix 6 */
static void sc_stop_during_ncm_requests(void)
{
    int rc;
    long long t;
    setup_configured(0, 0);
    fk_set_sync_hook(hook_sync, 0);
    fk_set_sync_delay(1000);
    t = run_main(0, &rc);
    CHECK(rc == 1);                 /* usb_open may succeed on the baseline; the program still ends with failure */
    /* fix 6: the request in flight takes its 1 s; the baseline makes all three (3 s) */
    CHECK(t >= 0 && t < 2 * STOP_MS);
    check_closed();
}

/* SIGTERM while reported() waits for the new interfaces after the configuration change. The iPhone came with
 * configuration 2 and nothing else is reported: usb_open selects configuration 6 and connects again (up to 4 times, 1 s
 * for each), the stack reports nothing. The select hook starts the SIGTERM from another thread, so it arrives in the
 * wait:
 * reported() returns, the loop gives up, usb_open fails with its live connection, which fail_usb closes (fix 7). The
 * unpatched main returns without closing it. */
static void sc_stop_in_reported(void)
{
    usbd_device_instance_t l[1];
    int rc;
    long long t;
    fk_reset();
    fk_set_carplay_on(1);
    l[0] = mk(2, 0, 2, 1);
    fk_set_round(0, l, 1);
    fk_set_mode(1, FK_NEVER);
    fk_set_select_hook(hook_select, 0);
    signal_when(BAR_SELECT);
    t = run_main(0, &rc);
    CHECK(rc == 1);
    CHECK(t >= 0 && t < STOP_MS);   /* -1: the SIGTERM was never sent (the select did not come) */
    check_closed();                 /* fix 7: every connection made was closed, the live one by usb_close */
}

/* SIGTERM between the configuration select and the first reconnect of the wired loop (raised on the thread that
 * selects,
 * so g_stop is set before the loop starts): no second connection is made, the first one is closed once, and usb_close
 * does not disconnect the handle a second time (fix 6, 7). The unpatched loop connects again first. */
static void sc_stop_between_select_and_reconnect(void)
{
    usbd_device_instance_t l[1];
    int rc;
    long long t;
    fk_reset();
    fk_set_carplay_on(1);
    l[0] = mk(2, 0, 2, 1);
    fk_set_round(0, l, 1);
    fk_set_mode(1, FK_NEVER);
    fk_set_select_hook(hook_select_term, 0);
    t = run_main(0, &rc);
    CHECK(rc == 1);
    CHECK(t >= 0 && t < STOP_MS);
    CHECK(fk_connects() == 1);   /* no connection after the stop */
    check_closed();
}

/* usbd_connect fails in the wired loop, at its `call`-th call overall (2: the first reconnect, 3: the second): the old
 * connection was disconnected, no new one exists, nothing is disconnected twice and nothing is leaked. Regression:
 * upstream's connect_stack already forgets the handle when the connection fails. */
static void connect_fails(unsigned call)
{
    usbd_device_instance_t l[1];
    int rc;
    fk_reset();
    fk_set_carplay_on(1);
    l[0] = mk(2, 0, 2, 1);
    fk_set_round(0, l, 1);
    fk_set_mode(1, FK_NEVER);
    fk_set_connect_fail(call);
    run_main(0, &rc);
    CHECK(rc == 1);
    CHECK(fk_connects() == call - 1);
    CHECK(fk_disconnects() == call - 1);
    check_closed();
}

static void sc_connect_fails_first_reconnect(void)
{
    connect_fails(2);
}

static void sc_connect_fails_second_reconnect(void)
{
    connect_fails(3);
}

/* the CarPlay configuration's interfaces are never reported: all 4 tries are made (a new connection each), usb_open
 * fails
 * with the last connection live, and exactly that one is closed by the caller's usb_close: 5 connections, 5 disconnects
 * (fix 7). The unpatched main leaves the last one open. */
static void sc_interfaces_never_reported(void)
{
    usbd_device_instance_t l[1];
    int rc;
    fk_reset();
    fk_set_carplay_on(1);
    l[0] = mk(2, 0, 2, 1);
    fk_set_round(0, l, 1);
    fk_set_mode(1, FK_NEVER);
    run_main(0, &rc);
    CHECK(rc == 1);
    CHECK(fk_connects() == 5);   /* the first, and one for each of the 4 tries */
    CHECK(fk_disconnects() == 5);
    check_closed();
}

/* the bridge board (--wireless) after a configuration change that is not reported: SIGTERM raised as it is selected:
 * the
 * connection is disconnected once and forgotten, no new one is made (fix 6, 7). The unpatched code connects again. */
static void sc_bridge_stop_in_reconnect(void)
{
    usbd_device_instance_t l[1];
    int rc;
    long long t;
    fk_reset();
    l[0] = mk_bridge(2, 0, 7, 1);   /* the board in a configuration other than the one with the NCM function (1) */
    fk_set_round(0, l, 1);
    fk_set_mode(1, FK_NEVER);
    fk_set_select_hook(hook_select_term, 0);
    t = run_main(1, &rc);
    CHECK(rc == 1);
    CHECK(t >= 0 && t < STOP_MS);
    CHECK(fk_connects() == 1);
    check_closed();
}

/* the bridge board reports its NCM control interface only: the wait for the data interface (6 s) ends at the SIGTERM
 * (fix 6, 7). */
static void sc_bridge_stop_in_ncm_data_wait(void)
{
    usbd_device_instance_t l[1];
    int rc;
    long long t;
    fk_reset();
    l[0] = mk_bridge(1, 0, 7, 1);
    fk_set_round(0, l, 1);
    fk_set_mode(1, FK_NEVER);
    fk_set_attach_hook(hook_attach_any, 0);
    t = run_main(1, &rc);
    CHECK(rc == 1);
    CHECK(t >= 0 && t < STOP_MS);
    check_closed();
}

/* asked to end before usb_open is called: it returns at once without touching the stack (fix 6) */
static void sc_open_when_stopped(void)
{
    struct usb u;
    g_stop = 1;
    CHECK(usb_open(&u, 60) == -1);
    CHECK(fk_connects() == 0);
    usb_close(&u);
    CHECK(fk_disconnects() == 0);
}

/* nbt_keygen is making the pairing keys (its pid file names a live process): SIGTERM while main waits for them: the
 * wait
 * ends, usb_open is not started and the stack is not touched (fix 6, 7). The unpatched usb_open still connects and main
 * leaves that connection open. */
static void sc_stop_waiting_for_keys(void)
{
    int rc;
    long long t;
    fk_reset();
    g_keys_running = 1;
    signal_when(BAR_KEYS);
    t = run_main(0, &rc);
    CHECK(rc == 1);
    CHECK(t >= 0 && t < 1500);   /* wait_for_keys sleeps a second at a time */
    CHECK(fk_connects() == 0);
    CHECK(fk_disconnects() == 0);
}

/* --hold: the USB part is up and main waits for the file; SIGTERM ends the wait; the connection is closed once and the
 * two NCM workers are joined, after the close (fix 7). The unpatched end closes the connection but joins nothing. */
static void sc_hold_sigterm(void)
{
    char* argv[] = {(char*)"nbt_carplay", (char*)"--state", (char*)".", (char*)"--hold",
                    (char*)"./no-such-hold-file", 0};
    int rc;
    long long t;
    setup_configured(0, 0);
    signal_when(BAR_NCM);
    t = run_args(5, argv, &rc);
    CHECK(rc == 1);
    CHECK(t >= 0 && t < 1500);
    check_closed();
    check_joined();
}

/* --hold, the file is there, the authentication chip does not answer: the start is given up, the connection is closed
 * once, the workers are joined (fix 7). */
static void sc_hold_chip_silent(void)
{
    char* argv[] = {(char*)"nbt_carplay", (char*)"--state", (char*)".", (char*)"--hold", (char*)".", 0};
    int rc;
    setup_configured(0, 0);
    g_acp_rc = -1;
    run_args(5, argv, &rc);
    CHECK(rc == 1);
    check_closed();
    check_joined();
}

/* --wireless-local has no USB side: AirPlay does not start, main fails through fail_usb(), which finds nothing to
 * close:
 * the stack is never touched and nothing is joined. Regression. */
static void sc_wireless_local_airplay_fails(void)
{
    char* argv[] = {(char*)"nbt_carplay", (char*)"--wireless-local", (char*)"--state", (char*)".", 0};
    int rc;
    fk_reset();
    g_airplay_rc = -1;
    run_args(4, argv, &rc);
    CHECK(rc == 1);
    CHECK(fk_connects() == 0);
    CHECK(fk_disconnects() == 0);
    CHECK(g_joins == 0);
}

/* usb_open fails after the multiplexor's pipes are open: the connection and the pipes are closed by the caller's
 * usb_close.
 * Regression: passes on both. */
static void sc_open_fails_then_close(void)
{
    struct usb u;
    setup_configured(0, 1);   /* no NCM data interface: usb_open fails after the multiplexor is open */
    CHECK(usb_open(&u, 60) == -1);
    CHECK(u.mux_in.pipe != 0);
    CHECK(fk_disconnects() == 0);   /* usb_open does not close: that is the caller's job */
    usb_close(&u);
    check_closed();
}

/* the same failure through nbt_carplay's main: the failed start closes the connection. fix 7 */
static void sc_main_open_fails(void)
{
    int rc;
    setup_configured(0, 1);
    run_main(0, &rc);
    CHECK(rc == 1);
    check_closed();
}

/* the NCM function cannot be started after the USB side is up: closed. fix 7 */
static void sc_main_ncm_start_fails(void)
{
    int rc;
    setup_configured(0, 0);
    g_ncm_start_rc = -1;
    run_main(0, &rc);
    CHECK(rc == 1);
    check_closed();
}

/* AirPlay does not start after the readers started: the USB side is closed before the program ends. fix 7 */
static void sc_main_airplay_fails(void)
{
    int rc;
    setup_configured(0, 0);
    g_airplay_rc = -1;
    run_main(0, &rc);
    CHECK(rc == 1);
    check_closed();
}

/* the NCM reader thread cannot be created: the failed start closes the connection (fix 7). No worker exists to join:
 * the watch thread (created first) is never joined, and the reader is the one that failed. */
static void sc_main_ncm_rx_creation_fails(void)
{
    int rc;
    setup_configured(0, 0);
    arm_wrap(2);   /* creations after the arming: the watch thread (1), the NCM reader (2) */
    run_main(0, &rc);
    CHECK(rc == 1);
    CHECK(g_wrap_count >= 2);
    check_closed();
}

/* the NCM notification thread cannot be created: the program goes on without it (the failure is ignored, as before).
 * Regression: passes on both. */
static void sc_main_ncm_notify_creation_fails(void)
{
    int rc;
    setup_configured(0, 0);
    signal_when(BAR_SESSION);
    arm_wrap(3);   /* the watch (1), the NCM reader (2), the notification thread (3) */
    run_main(0, &rc);
    CHECK(rc == 0);
    CHECK(g_wrap_count >= 3);
    check_closed();
}

/* ---- scenarios: the end of a session ---- */

/* the wired session (CarPlay configuration, iAP2 running) ends at SIGTERM; a read is left with the stack. The
 * connection is
 * closed once and the two NCM workers are joined, after that (fix 7: the unpatched end joins nothing). */
static void sc_wired_session_end(void)
{
    int rc;
    long long t;
    setup_configured(0, 0);
    g_carkit_pending = 1;
    signal_when(BAR_SESSION);
    t = run_main(0, &rc);
    CHECK(rc == 0);
    CHECK(t >= 0 && t < 1500);
    check_closed();
    check_joined();   /* fix 7: the normal end joins the workers too, after usb_close */
}

/* the wireless session: the bridge board (1d6b:0104, one configuration with NCM), its relay's lines, the iAP2 link over
 * Bluetooth; ends at SIGTERM, joins as above (gone_watch would end the process 2 s after g_stop). Fix 7. */
static void sc_wireless_session_end(void)
{
    usbd_device_instance_t l[2];
    int rc;
    long long t;
    fk_reset();
    l[0] = mk_bridge(1, 0, 7, 1);   /* NCM control */
    l[1] = mk_bridge(1, 1, 7, 1);   /* NCM data */
    fk_set_round(0, l, 2);
    fk_set_mode(1, FK_NEVER);
    g_sessions = 1;
    g_relay_script = "nbt-bridge 1\nbt 00:11:22:33:44:55\nbssid 02:00:00:00:00:01\nssid nbt-test\n"
                     "psk not-a-secret\nchannel 36\nsecurity 2\nend\niap2 00:11:22:33:44:55\n";
    g_relay_pos = 0;
    signal_when(BAR_SESSION);
    t = run_main(1, &rc);
    CHECK(rc == 0);
    CHECK(t >= 0 && t < 1500);
    check_closed();
    check_joined();   /* fix 7: gone_watch ends the process 2 s after g_stop; the joins come after the disconnect */
}

/* ---- scenarios: removals and the unplug ---- */

/* the iPhone's old configuration is removed while the CarPlay configuration comes up (before arming): no unplug.
 * Regression. */
static void sc_removal_before_arming(void)
{
    usbd_device_instance_t r0 = mk(2, 0, 2, 1), post = mk(2, 0, 3, 1), l[5];
    struct usb u;
    unsigned n;
    fk_reset();
    fk_set_round(0, &r0, 1);
    fk_set_post_carplay(&post, 1);
    fk_set_mode(1, FK_NEVER);
    n = cfg6_list(l, 3, 1, 0, 0);
    fk_set_round(1, l, n);        /* the new connection after the select (the loop of usb_open) reports it */
    fk_set_remove_on_select(1);   /* the removal of the device's old configuration, on the select */
    CHECK(usb_open(&u, 60) == 0);
    CHECK(usb_gone() == 0);
    usb_close(&u);
    check_closed();
}

/* after arming: the session's own instance is removed -> the unplug; another device's removal is not. Regression. */
static void sc_unplug_exact(void)
{
    struct usb u;
    usbd_device_instance_t mine = mk(6, 1, 2, 1), other = mk(6, 1, 8, 8);
    setup_configured(0, 0);
    CHECK(usb_open(&u, 60) == 0);
    fk_remove_instance(&other);
    CHECK(usb_gone() == 0);
    fk_remove_instance(&mine);
    CHECK(usb_gone() == 1);
    usb_close(&u);
    check_closed();
}

/* after arming: a removal of the session's device that matches no instance exactly (a removal of the whole device)
 * is an unplug too. Regression. */
static void sc_unplug_whole_device(void)
{
    struct usb u;
    usbd_device_instance_t whole = mk(6, 9, 2, 1);
    setup_configured(0, 0);
    CHECK(usb_open(&u, 60) == 0);
    fk_remove_instance(&whole);
    CHECK(usb_gone() == 1);
    usb_close(&u);
    check_closed();
}

/* instances removed again before the attach are skipped by it: the attach goes to the current device. Regression. */
static void sc_removed_instances_skipped(void)
{
    static const unsigned ifc[4] = {0, 1, 3, 4};
    usbd_device_instance_t l[8], old[4];
    struct usb u;
    unsigned k, n = 0, i, from_old = 0;
    fk_reset();
    fk_set_carplay_on(1);
    for (k = 0; k < 4; ++k) {
        old[k] = mk(6, ifc[k], 2, 1);   /* the device number that went away again */
        l[n++] = old[k];
    }
    for (k = 0; k < 4; ++k)
        l[n++] = mk(6, ifc[k], 5, 1);   /* the device number that is there now */
    fk_set_round(0, l, n);
    fk_set_removals_after_round0(old, 4);
    fk_set_mode(1, FK_NEVER);
    CHECK(usb_open(&u, 60) == 0);
    for (i = 0; i < fk_attach_count(); ++i)
        if (fk_attach_get(i).devno == 2)
            ++from_old;
    CHECK(from_old == 0);
    CHECK(u.mux_in.pipe != 0);
    usb_close(&u);
    check_closed();
}

struct reader {
    int saw;
};

static struct reader g_rd[3];
static usbd_device_instance_t g_mine;

static void* reader_thread(void* a)
{
    struct reader* r = (struct reader*)a;
    unsigned i;
    fk_barrier_signal(BAR_READERS);
    for (i = 0; i < 5000 && !usb_gone(); ++i)
        usleep(1000);
    r->saw = usb_gone();
    return 0;
}

static void* remover_thread(void* a)
{
    (void)a;
    fk_barrier_wait(BAR_READERS, 2000);
    fk_remove_instance(&g_mine);   /* the removal callback runs while the readers call usb_gone */
    return 0;
}

/* the unplug's removal callback racing three readers of usb_gone: all see it, no lost update. Functional: regression.
 * Under -fsanitize=thread the baseline reports the unsynchronised g_gone / g_armed (fix 3). */
static void sc_removal_races_readers(void)
{
    struct usb u;
    pthread_t rt[3], t;
    int i;
    setup_configured(0, 0);
    g_mine = mk(6, 1, 2, 1);
    CHECK(usb_open(&u, 60) == 0);
    for (i = 0; i < 3; ++i) {
        g_rd[i].saw = 0;
        pthread_create(&rt[i], 0, reader_thread, &g_rd[i]);
    }
    pthread_create(&t, 0, remover_thread, 0);
    pthread_join(t, 0);
    for (i = 0; i < 3; ++i)
        pthread_join(rt[i], 0);
    for (i = 0; i < 3; ++i)
        CHECK(g_rd[i].saw == 1);
    CHECK(usb_gone() == 1);
    usb_close(&u);
    check_closed();
}

/* ---- scenario table and runner ---- */

struct scen {
    const char* name;
    void (*fn)(void);
};

static const struct scen g_scen[] = {
    {"start: SIGTERM while waiting for an iPhone (fix 7)", sc_stop_while_waiting_for_iphone},
    {"start: SIGTERM at the start of the settle (fix 7)", sc_stop_at_settle},
    {"start: SIGTERM during the multiplexor attach wait (fix 6, 7)", sc_stop_during_mux_wait},
    {"start: SIGTERM during the NCM data attach wait (fix 6, 7)", sc_stop_during_ncm_data_wait},
    {"start: SIGTERM during the NCM class requests (fix 6)", sc_stop_during_ncm_requests},
    {"start: SIGTERM while reported() waits after the configuration change (fix 7)", sc_stop_in_reported},
    {"start: SIGTERM between the select and the reconnect, wired (fix 6, 7)", sc_stop_between_select_and_reconnect},
    {"start: usbd_connect fails in the wired loop, first reconnect (regression)", sc_connect_fails_first_reconnect},
    {"start: usbd_connect fails in the wired loop, second reconnect (regression)", sc_connect_fails_second_reconnect},
    {"start: interfaces never reported, 4 tries, one live connection closed (fix 7)", sc_interfaces_never_reported},
    {"start: SIGTERM between the select and the reconnect, bridge (fix 6, 7)", sc_bridge_stop_in_reconnect},
    {"start: SIGTERM during the bridge's NCM data attach wait (fix 6, 7)", sc_bridge_stop_in_ncm_data_wait},
    {"start: usb_open when already asked to end (fix 6)", sc_open_when_stopped},
    {"start: SIGTERM while waiting for nbt_keygen's keys (fix 6, 7)", sc_stop_waiting_for_keys},
    {"hold: SIGTERM while waiting for the file, workers joined (fix 7)", sc_hold_sigterm},
    {"hold: the chip does not answer, workers joined (fix 7)", sc_hold_chip_silent},
    {"start: --wireless-local, AirPlay start fails, no USB call (regression)", sc_wireless_local_airplay_fails},
    {"start: usb_open fails after partial acquisition, usb_close ends it (regression)", sc_open_fails_then_close},
    {"start: usb_open fails after partial acquisition, main closes (fix 7)", sc_main_open_fails},
    {"start: NCM start fails, closed (fix 7)", sc_main_ncm_start_fails},
    {"start: AirPlay start fails, closed (fix 7)", sc_main_airplay_fails},
    {"start: NCM reader creation fails, closed (fix 7)", sc_main_ncm_rx_creation_fails},
    {"start: NCM notification creation fails, session goes on (regression)", sc_main_ncm_notify_creation_fails},
    {"end: wired session ends at SIGTERM, workers joined after the close (fix 7)", sc_wired_session_end},
    {"end: wireless session ends at SIGTERM, workers joined after the close, bridge 1d6b:0104 (fix 7)",
     sc_wireless_session_end},
    {"unplug: removal before arming is no unplug (regression)", sc_removal_before_arming},
    {"unplug: exact removal after arming sets usb_gone (regression)", sc_unplug_exact},
    {"unplug: whole-device removal after arming sets usb_gone (regression)", sc_unplug_whole_device},
    {"attach: removed instances are skipped (regression)", sc_removed_instances_skipped},
    {"unplug: removal callback racing usb_gone readers (fix 3, TSan)", sc_removal_races_readers},
};

#define NSCEN (sizeof(g_scen) / sizeof(g_scen[0]))

static int child(const struct scen* s, int fd)
{
    int res[2];
    g_name = s->name;
    alarm(90);
    s->fn();
    res[0] = g_pass;
    res[1] = g_fail;
    if (write(fd, res, sizeof(res)) != (ssize_t)sizeof(res))
        _exit(99);
    _exit(0);
}

int main(void)
{
    pid_t pid[NSCEN];
    int fds[NSCEN][2];
    unsigned i, scen_ok = 0, scen_bad = 0, checks_ok = 0, checks_bad = 0;
    const char* only = getenv("LIFECYCLE_ONLY");
    g_verbose = getenv("LIFECYCLE_VERBOSE") != 0;
    setvbuf(stdout, 0, _IOLBF, 0);
    for (i = 0; i < NSCEN; ++i) {
        pid[i] = 0;
        if (only && !strstr(g_scen[i].name, only))
            continue;
        if (pipe(fds[i]))
            return 2;
        fflush(stdout);
        pid[i] = fork();
        if (pid[i] < 0)
            return 2;
        if (pid[i] == 0) {
            close(fds[i][0]);
            return child(&g_scen[i], fds[i][1]);
        }
        close(fds[i][1]);
    }
    for (i = 0; i < NSCEN; ++i) {
        int res[2] = {0, 0}, st = 0, ok;
        if (!pid[i])
            continue;
        waitpid(pid[i], &st, 0);
        ok = read(fds[i][0], res, sizeof(res)) == (ssize_t)sizeof(res) && WIFEXITED(st) && WEXITSTATUS(st) == 0;
        close(fds[i][0]);
        if (!ok) {
            ++scen_bad;
            ++checks_bad;
            printf("FAIL %s: ended abnormally (status 0x%x)\n", g_scen[i].name, (unsigned)st);
            continue;
        }
        checks_ok += (unsigned)res[0];
        checks_bad += (unsigned)res[1];
        if (res[1]) {
            ++scen_bad;
            printf("FAIL %s (%d of %d checks failed)\n", g_scen[i].name, res[1], res[0] + res[1]);
        } else {
            ++scen_ok;
            printf("ok   %s (%d checks)\n", g_scen[i].name, res[0]);
        }
    }
    printf("lifecycle: %u scenarios, %u passed, %u failed; checks: %u passed, %u failed\n", (unsigned)NSCEN, scen_ok,
           scen_bad, checks_ok, checks_bad);
    return scen_bad ? 1 : 0;
}
