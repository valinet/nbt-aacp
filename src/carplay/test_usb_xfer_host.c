/* nbt_carplay host test: the transfer layer of the CarPlay USB code (usb_xfer, usb_close) of cp_usb.c, white-box.
 * SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 the NBT Android Auto contributors
 *
 * This file includes cp_usb.c, so it uses its static state (g_closing) and its helpers (done, wait_done). It only
 * uses internals that exist in the unpatched cp_usb.c as well as in the patched one (struct usb_pipe fields,
 * g_closing, done, wait_done, usb_fs_read): it builds unchanged against both, so a defect shows as a failed check
 * and not as a build error. The USB stack is test_host/fake_usbdi.c on top of test_usb_stub/sys/usbdi.h, not the QNX
 * stack; what it assumes is listed in the fake. Only the transfer scenarios are here (no usb_open): the start and the
 * session are in test_usb_lifecycle_host.c.
 *
 * Every scenario runs in a child process (own statics, own alarm). XFER_ONLY=text runs the scenarios whose name
 * contains text. Runtime: about 10 s (the 2 s waits of usb_xfer / usb_close on the failing paths).
 *
 * Build and run (WSL or Linux, repository root, gcc 13; cp_usb.c is included by the test, so it is not listed; for
 * -m32 add -m32, for the sanitizer runs -fsanitize=address,undefined or -fsanitize=thread, to compile and link):
 *   gcc -std=gnu99 -Wall -Wextra -pthread -Isrc/carplay/test_usb_stub -Isrc/carplay src/carplay/test_usb_xfer_host.c \
 *       src/carplay/test_host/fake_usbdi.c src/carplay/test_host/cp_clock_stub.c -o test_usb_xfer && ./test_usb_xfer
 */
#include <errno.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include "cp.h"
#include "cp_usb.c"   /* the unit under test, with its static state */

#define BAR_IN_IO 1   /* fake barriers used by the scenarios */
#define BAR_CLOSED 2

enum { FK_OK, FK_NEVER, FK_ERR };
enum { FKA_NOW, FKA_LATE, FKA_NEVER };

void fk_reset(void);
void fk_set_mode(int in, int mode);
void fk_set_abort(int mode, int rc, unsigned delay_ms);
void fk_set_abort_hook(void (*fn)(void*), void* arg);
void fk_set_io_hook(unsigned char addr, void (*fn)(void*), void* arg);
void fk_set_payload(const unsigned char* p, unsigned n);
void fk_set_actual_override(int in, int on, unsigned actual);
void fk_set_submit_error(int rc, unsigned count);
void fk_set_packet(unsigned packet);
unsigned fk_pipe_last_len(struct usbd_pipe* p);
void fk_complete_pipe(unsigned char addr, unsigned status, unsigned actual);
void fk_barrier_signal(unsigned id);
int fk_barrier_wait(unsigned id, unsigned ms);
unsigned fk_connects(void);
unsigned fk_disconnects(void);
unsigned fk_aborts(void);
unsigned fk_pending_now(void);
unsigned fk_pending_at_disconnect(void);
unsigned fk_io_after_disconnect(void);
unsigned fk_abort_after_disconnect(void);
unsigned fk_pipe_io(struct usbd_pipe* p);
unsigned fk_pipe_aborts(struct usbd_pipe* p);
struct usbd_pipe* fk_make_pipe(unsigned char addr);
unsigned fk_out_submits(void);
unsigned fk_last_out(unsigned char* b, unsigned n);

/* ---- stubs: the log, time, random numbers and the options of nbt_carplay.c ---- */

struct cp_options g_opt;
volatile int g_stop;

static pthread_mutex_t g_lm = PTHREAD_MUTEX_INITIALIZER;
static char g_log[4096];
static size_t g_log_len;

void say(const char* fmt, ...)
{
    char line[512];
    va_list ap;
    size_t n;
    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    n = strlen(line);
    pthread_mutex_lock(&g_lm);   /* the closer thread logs too */
    if (g_log_len + n + 2 < sizeof(g_log)) {
        memcpy(g_log + g_log_len, line, n);
        g_log_len += n;
        g_log[g_log_len++] = '\n';
        g_log[g_log_len] = 0;
    }
    pthread_mutex_unlock(&g_lm);
}

static int logged(const char* s)
{
    int r;
    pthread_mutex_lock(&g_lm);
    r = strstr(g_log, s) != 0;
    pthread_mutex_unlock(&g_lm);
    return r;
}

/* how many log lines contain s */
static unsigned logged_n(const char* s)
{
    unsigned n = 0;
    const char* p;
    pthread_mutex_lock(&g_lm);
    for (p = strstr(g_log, s); p; p = strstr(p + 1, s))
        ++n;
    pthread_mutex_unlock(&g_lm);
    return n;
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

void cp_step(int rank, const char* fmt, ...)
{
    (void)rank;
    (void)fmt;
}

void cp_random(void* out, size_t n)
{
    memset(out, 0x5a, n);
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

/* a connection for usb_close (no instances: the fake reports none) */
static void x_open(struct usb* u)
{
    static usbd_funcs_t funcs;
    usbd_connect_parm_t parm;
    memset(u, 0, sizeof(*u));
    memset(&parm, 0, sizeof(parm));
    memset(&funcs, 0, sizeof(funcs));
    parm.funcs = &funcs;
    if (usbd_connect(&parm, &u->conn) != EOK)
        u->conn = 0;
}

/* a pipe of the connection: `size` is the transfer size the caller may use, `bufsize` the buffer the pipe owns */
static void pipe_setup(struct usb_pipe* p, unsigned char addr, int in, unsigned size, unsigned bufsize)
{
    memset(p, 0, sizeof(*p));
    p->pipe = fk_make_pipe(addr);
    p->urb = usbd_alloc_urb(0);
    p->buf = (unsigned char*)usbd_alloc(bufsize);
    p->size = size;
    p->in = in;
    pthread_mutex_init(&p->m, 0);
    cond_init_mono(&p->c);
}

/* the same on a link with `packet`-byte bulk packets: as open_bulk sets it (64: full speed, a read asks for 4096 at
 * most) */
static void pipe_setup_link(struct usb_pipe* p, unsigned char addr, int in, unsigned size, unsigned packet)
{
    pipe_setup(p, addr, in, size, size);
    p->ep = addr;
    p->packet = packet;
    p->max_in = in ? usb_fs_read(packet, size) : 0;
}

static int canary_ok(const unsigned char* b, unsigned from, unsigned to)
{
    unsigned i;
    for (i = from; i < to; ++i)
        if (b[i] != 0xab)
            return 0;
    return 1;
}

/* ---- scenarios ---- */

/* a read has passed its checks and is handing its transfer to the stack when usb_close runs: the close waits for it */
static void* x1_closer(void* a)
{
    fk_barrier_wait(BAR_IN_IO, 2000);
    usb_close((struct usb*)a);
    fk_barrier_signal(BAR_CLOSED);
    return 0;
}

static void x1_hook(void* arg)
{
    (void)arg;
    fk_barrier_signal(BAR_IN_IO);
    /* the baseline's close ends well within this; the patched usb_close waits for g_xm, which the reader holds while
     * this hook runs, so there the hook always runs into its 1 s timeout */
    fk_barrier_wait(BAR_CLOSED, 1000);
}

/* fix 4. Baseline: the close disconnects, the read then hands a transfer to the stack after the disconnect. */
static void sc_submit_racing_close(void)
{
    struct usb u;
    pthread_t t;
    unsigned char buf[16];
    unsigned act = 0;
    x_open(&u);
    pipe_setup(&u.ncm_in, 0x81, 1, 64, 64);
    fk_set_mode(1, FK_NEVER);
    fk_set_io_hook(0x81, x1_hook, 0);
    pthread_create(&t, 0, x1_closer, &u);
    usb_xfer(&u.ncm_in, buf, 16, 20, &act);
    pthread_join(t, 0);
    CHECK(fk_disconnects() == 1);
    CHECK(fk_io_after_disconnect() == 0);
    CHECK(fk_pending_now() == 0);
    CHECK(fk_pending_at_disconnect() == 0);
}

static pthread_t g_x2_t;
static int g_x2_started;

static void* x2_closer(void* a)
{
    usb_close((struct usb*)a);
    fk_barrier_signal(BAR_CLOSED);
    return 0;
}

/* the writer's timeout abort is about to take effect: the close starts on another thread, first */
static void x2_abort_hook(void* arg)
{
    g_x2_started = pthread_create(&g_x2_t, 0, x2_closer, arg) == 0;
    /* the baseline's close ends well within this; the patched usb_close waits for g_xm, which the writer holds while
     * this hook runs, so there the hook always runs into its 1 s timeout */
    fk_barrier_wait(BAR_CLOSED, 1000);
}

/* fix 4. Baseline: the writer's own abort runs after the disconnect (the close has aborted the transfer already). */
static void sc_timeout_abort_racing_close(void)
{
    struct usb u;
    unsigned char buf[16];
    unsigned act = 0;
    int rc;
    x_open(&u);
    pipe_setup(&u.ncm_out, 0x01, 0, 64, 64);
    fk_set_mode(0, FK_NEVER);
    fk_set_abort_hook(x2_abort_hook, &u);
    rc = usb_xfer(&u.ncm_out, buf, 16, 20, &act);
    if (g_x2_started)
        pthread_join(g_x2_t, 0);
    CHECK(g_x2_started);
    CHECK(rc == ETIMEDOUT);
    CHECK(fk_abort_after_disconnect() == 0);
    CHECK(fk_disconnects() == 1);
    CHECK(fk_pending_at_disconnect() == 0);
}

/* regression: the stack ends a read after the caller gave up on it; the next call gets that data */
static void sc_delayed_completion(void)
{
    static unsigned char data[16];
    struct usb u;
    unsigned char buf[16];
    unsigned act = 99;
    int rc1, rc2;
    memset(data, 0x6b, sizeof(data));
    x_open(&u);
    pipe_setup(&u.ncm_in, 0x81, 1, 64, 64);
    fk_set_mode(1, FK_NEVER);
    memset(buf, 0, sizeof(buf));
    rc1 = usb_xfer(&u.ncm_in, buf, 16, 20, &act);
    CHECK(rc1 == ETIMEDOUT);
    CHECK(act == 0);
    CHECK(u.ncm_in.pending == 1);
    fk_set_payload(data, 16);
    fk_complete_pipe(0x81, USBD_STATUS_CMP, 16);
    rc2 = usb_xfer(&u.ncm_in, buf, 16, 20, &act);
    CHECK(rc2 == 0);
    CHECK(act == 16);
    CHECK(memcmp(buf, data, 16) == 0);
    CHECK(u.ncm_in.pending == 0);
    usb_close(&u);
    CHECK(fk_disconnects() == 1);
    CHECK(fk_pending_at_disconnect() == 0);
}

/* regression: a read whose transfer is still with the stack is not submitted again; the completion is its result */
static void sc_pending_in_reuse(void)
{
    static unsigned char data[16];
    struct usb u;
    unsigned char buf[16];
    unsigned act = 0;
    int rc1, rc2, rc3;
    memset(data, 0x3c, sizeof(data));
    x_open(&u);
    pipe_setup(&u.ncm_in, 0x81, 1, 64, 64);
    fk_set_mode(1, FK_NEVER);
    rc1 = usb_xfer(&u.ncm_in, buf, 16, 20, &act);
    rc2 = usb_xfer(&u.ncm_in, buf, 16, 20, &act);
    CHECK(rc1 == ETIMEDOUT);
    CHECK(rc2 == ETIMEDOUT);
    CHECK(fk_pipe_io(u.ncm_in.pipe) == 1);   /* still the first transfer */
    fk_set_payload(data, 16);
    fk_complete_pipe(0x81, USBD_STATUS_CMP, 16);
    rc3 = usb_xfer(&u.ncm_in, buf, 16, 20, &act);
    CHECK(rc3 == 0);
    CHECK(act == 16);
    CHECK(memcmp(buf, data, 16) == 0);
    CHECK(fk_pipe_io(u.ncm_in.pipe) == 1);
    usb_close(&u);
}

/* regression: a write that the stack never completes, its abort does not either: the close aborts again, waits 2 s
 * twice, reports the transfer and disconnects anyway (the policy of usb_close, unchanged) */
static void sc_missing_completion(void)
{
    struct usb u;
    unsigned char buf[16];
    unsigned act = 0;
    int rc;
    x_open(&u);
    pipe_setup(&u.ncm_out, 0x01, 0, 64, 64);
    memset(buf, 0x22, sizeof(buf));
    fk_set_mode(0, FK_NEVER);
    fk_set_abort(FKA_NEVER, EOK, 0);
    rc = usb_xfer(&u.ncm_out, buf, 16, 20, &act);
    CHECK(rc == EIO);
    CHECK(u.ncm_out.pending == 1);
    usb_close(&u);
    CHECK(fk_disconnects() == 1);
    CHECK(fk_pending_at_disconnect() == 1);   /* disconnected with the transfer still with the stack: reported */
    CHECK(logged("did not end before the disconnect"));
    CHECK(u.conn == 0);
}

/* regression: the completion is delivered inside usbd_io (FK_OK) and inside usbd_abort_pipe (FKA_NOW): no deadlock */
static void sc_sync_completion(void)
{
    static const unsigned char four[4] = {'A', 'B', 'C', 'D'};
    struct usb u;
    unsigned char buf[32];
    unsigned act = 0;
    int rc;
    x_open(&u);
    pipe_setup(&u.ncm_out, 0x01, 0, 64, 64);
    pipe_setup(&u.ncm_in, 0x81, 1, 64, 64);
    alarm(30);   /* a deadlock ends the child with SIGALRM: a failure */
    fk_set_mode(0, FK_OK);
    memset(buf, 'x', sizeof(buf));
    rc = usb_xfer(&u.ncm_out, buf, 16, 20, &act);
    CHECK(rc == 0);
    CHECK(act == 16);
    fk_set_mode(1, FK_OK);
    fk_set_payload(four, 4);
    rc = usb_xfer(&u.ncm_in, buf, 4, 20, &act);
    CHECK(rc == 0);
    CHECK(act == 4);
    CHECK(memcmp(buf, four, 4) == 0);
    fk_set_mode(0, FK_NEVER);
    fk_set_abort(FKA_NOW, EOK, 0);
    /* the timeout's abort completes the transfer inside usbd_abort_pipe */
    rc = usb_xfer(&u.ncm_out, buf, 16, 20, &act);
    CHECK(rc == ETIMEDOUT);
    CHECK(u.ncm_out.pending == 0);
    CHECK(fk_pipe_aborts(u.ncm_out.pipe) == 1);
    alarm(0);
}

/* regression: a submission the stack refuses: EIO, nothing pending, and the next write goes out */
static void sc_failed_submission(void)
{
    struct usb u;
    unsigned char buf[16];
    unsigned act = 99;
    int rc1, rc2;
    memset(buf, 0x44, sizeof(buf));
    x_open(&u);
    pipe_setup(&u.ncm_out, 0x01, 0, 64, 64);
    fk_set_mode(0, FK_OK);
    fk_set_submit_error(EIO, 1);
    rc1 = usb_xfer(&u.ncm_out, buf, 16, 20, &act);
    CHECK(rc1 == EIO);
    CHECK(act == 0);
    CHECK(u.ncm_out.pending == 0);
    rc2 = usb_xfer(&u.ncm_out, buf, 16, 20, &act);
    CHECK(rc2 == 0);
    CHECK(act == 16);
    CHECK(fk_pipe_io(u.ncm_out.pipe) == 2);
    usb_close(&u);
    CHECK(fk_pending_at_disconnect() == 0);
}

/* fix 5. A write whose abort failed stays with the stack: the next write is refused at once, is not submitted, and does
 * not abort again. Baseline: it aborts a second time and waits 2 s. */
static void sc_failed_abort_outstanding(void)
{
    struct usb u;
    unsigned char first[16], second[16];
    unsigned act1 = 99, act2 = 99;
    int rc1, rc2;
    long long t;
    x_open(&u);
    pipe_setup(&u.ncm_out, 0x01, 0, 64, 64);
    memset(first, 0x11, sizeof(first));
    memset(second, 0x55, sizeof(second));
    fk_set_mode(0, FK_NEVER);
    fk_set_abort(FKA_NEVER, EIO, 0);
    rc1 = usb_xfer(&u.ncm_out, first, 16, 20, &act1);
    CHECK(rc1 == EIO);
    CHECK(act1 == 0);
    t = ms_now();
    rc2 = usb_xfer(&u.ncm_out, second, 16, 20, &act2);
    t = ms_now() - t;
    CHECK(rc2 == EIO);
    CHECK(act2 == 0);
    CHECK(t < 500);
    CHECK(fk_pipe_io(u.ncm_out.pipe) == 1);
    CHECK(fk_pipe_aborts(u.ncm_out.pipe) == 1);
    CHECK(u.ncm_out.buf[0] == 0x11);   /* the first payload is still the buffer's: the second was not copied in */
}

/* fix 5. The stack ends the old write late; the next write is a new transfer with its own payload and result. Baseline:
 * the old completion is taken as the new write's result and nothing new is sent. */
static void sc_new_payload_after_completion(void)
{
    struct usb u;
    unsigned char first[16], second[16], sent[64];
    unsigned act1 = 99, act2 = 99;
    int rc1, rc2;
    x_open(&u);
    pipe_setup(&u.ncm_out, 0x01, 0, 64, 64);
    memset(first, 0x11, sizeof(first));
    memset(second, 0x77, sizeof(second));
    fk_set_mode(0, FK_NEVER);
    fk_set_abort(FKA_NEVER, EIO, 0);
    rc1 = usb_xfer(&u.ncm_out, first, 16, 20, &act1);
    CHECK(rc1 == EIO);
    fk_complete_pipe(0x01, USBD_STATUS_CMP, 16);   /* the old transfer ends, late */
    fk_set_mode(0, FK_OK);
    rc2 = usb_xfer(&u.ncm_out, second, 16, 20, &act2);
    CHECK(rc2 == 0);
    CHECK(act2 == 16);
    CHECK(fk_pipe_io(u.ncm_out.pipe) == 2);
    CHECK(fk_last_out(sent, 16) == 16);
    CHECK(sent[0] == 0x77 && sent[15] == 0x77);
    CHECK(fk_out_submits() == 2);
}

/* fix 5. The old write ends late, but the iPhone is gone by then: the new payload is not submitted to it. Baseline:
 * the old
 * completion is taken as the new write's result (reported as sent, nothing was). */
static void sc_new_payload_after_unplug(void)
{
    struct usb u;
    unsigned char first[16], second[16];
    unsigned act1 = 99, act2 = 99;
    int rc1, rc2;
    x_open(&u);
    pipe_setup(&u.ncm_out, 0x01, 0, 64, 64);
    memset(first, 0x11, sizeof(first));
    memset(second, 0x77, sizeof(second));
    fk_set_mode(0, FK_NEVER);
    fk_set_abort(FKA_NEVER, EIO, 0);
    rc1 = usb_xfer(&u.ncm_out, first, 16, 20, &act1);
    CHECK(rc1 == EIO);
    fk_complete_pipe(0x01, USBD_STATUS_CMP, 16);   /* the old transfer ends, late */
    g_gone = 1;                      /* and the iPhone is gone */
    fk_set_mode(0, FK_OK);
    rc2 = usb_xfer(&u.ncm_out, second, 16, 20, &act2);
    CHECK(rc2 == EINVAL);
    CHECK(act2 == 0);
    CHECK(fk_pipe_io(u.ncm_out.pipe) == 1);
    CHECK(fk_out_submits() == 1);
    CHECK(u.ncm_out.buf[0] == 0x11);   /* the second payload was not copied in */
}

/* fix 5. The actual count the stack reports is bounded: an IN copy moves min(actual, n, p->size) bytes and reports
 * that,
 * an OUT reports min(actual, n). The caller's buffer has a canary behind its n bytes; the pipe's own buffer is larger
 * than p->size, so a copy of the stack's full count stays inside memory the test owns. */
static void sc_buffer_bounds(void)
{
    struct usb u;
    unsigned char dst[256], src[64];
    unsigned act = 0;
    int rc;

    /* (a) IN, n 16 within size 64, the stack reports 100 */
    x_open(&u);
    pipe_setup(&u.ncm_in, 0x81, 1, 64, 128);
    fk_set_mode(1, FK_OK);
    fk_set_actual_override(1, 1, 100);
    memset(dst, 0xab, sizeof(dst));
    rc = usb_xfer(&u.ncm_in, dst, 16, 20, &act);
    CHECK(rc == 0);
    CHECK(act == 16);
    CHECK(canary_ok(dst, 16, 256));

    /* (b) IN, n = size = 64, the stack reports 100 */
    x_open(&u);
    pipe_setup(&u.ncm_in, 0x81, 1, 64, 128);
    fk_set_actual_override(1, 1, 100);
    memset(dst, 0xab, sizeof(dst));
    act = 0;
    rc = usb_xfer(&u.ncm_in, dst, 64, 20, &act);
    CHECK(rc == 0);
    CHECK(act == 64);
    CHECK(canary_ok(dst, 64, 256));
    fk_set_actual_override(1, 0, 0);

    /* (c) OUT, n 16, the stack reports 40 */
    x_open(&u);
    pipe_setup(&u.ncm_out, 0x01, 0, 64, 64);
    fk_set_mode(0, FK_OK);
    fk_set_actual_override(0, 1, 40);
    memset(src, 0x66, sizeof(src));
    act = 0;
    rc = usb_xfer(&u.ncm_out, src, 16, 20, &act);
    CHECK(rc == 0);
    CHECK(act == 16);
    fk_set_actual_override(0, 0, 0);
}

/* regression: usb_close on a struct that a failed usb_open left half open (a connection, an idle pipe), twice; a
 * transfer after the close is refused */
static void sc_close_half_open(void)
{
    struct usb u;
    unsigned char b[16];
    unsigned act = 0;
    long long t;
    memset(&u, 0, sizeof(u));
    usb_close(&u);
    CHECK(fk_disconnects() == 0);
    CHECK(u.conn == 0);
    x_open(&u);
    pipe_setup(&u.mux_in, 0x82, 1, 64, 64);
    usb_close(&u);
    CHECK(fk_disconnects() == 1);
    CHECK(fk_aborts() == 0);   /* no pipe had a transfer: nothing to abort */
    CHECK(u.conn == 0);
    t = ms_now();
    usb_close(&u);
    t = ms_now() - t;
    CHECK(fk_disconnects() == 1);
    CHECK(t < 500);
    CHECK(usb_xfer(&u.mux_in, b, 16, 20, &act) == EINVAL);
}

/* PR #144's full-speed clamp is still applied at submission: a read of 16384 on a link with 64-byte packets is handed
 * to
 * the stack as 4096, one of 1000 as 1000; with 512-byte packets nothing is cut. Regression (the unpatched code does it
 * too). */
static void sc_fs_clamp(void)
{
    static unsigned char dst[16384];
    struct usb u;
    unsigned act = 0;
    x_open(&u);
    pipe_setup_link(&u.mux_in, 0x82, 1, 16384, 64);
    pipe_setup_link(&u.ncm_in, 0x81, 1, 18432, 512);
    fk_set_mode(1, FK_NEVER);
    CHECK(usb_xfer(&u.mux_in, dst, 16384, 10, &act) == ETIMEDOUT);
    CHECK(fk_pipe_last_len(u.mux_in.pipe) == 4096);
    fk_complete_pipe(0x82, USBD_STATUS_CMP, 0);
    CHECK(usb_xfer(&u.mux_in, dst, 1000, 10, &act) == ETIMEDOUT);   /* takes the completed one (no data) */
    CHECK(usb_xfer(&u.mux_in, dst, 1000, 10, &act) == ETIMEDOUT);   /* a new submission */
    CHECK(fk_pipe_last_len(u.mux_in.pipe) == 1000);
    CHECK(usb_xfer(&u.ncm_in, dst, 18432, 10, &act) == ETIMEDOUT);
    CHECK(fk_pipe_last_len(u.ncm_in.pipe) == 18432);   /* high speed: as it was */
    usb_close(&u);
    CHECK(fk_pending_at_disconnect() == 0);
}

/* A read that timed out and then completes is delivered whole by the next call: the clamp belongs to the submission and
 * does not cut a transfer that is already with the stack, and the copy never goes beyond the caller's buffer. */
static void sc_fs_pending_read_whole(void)
{
    static unsigned char data[4096], big[16384 + 64], small[2048 + 64];
    struct usb u;
    unsigned act = 0, i;
    int rc;
    for (i = 0; i < sizeof(data); ++i)
        data[i] = (unsigned char)(i * 7 + 1);
    x_open(&u);
    pipe_setup_link(&u.mux_in, 0x82, 1, 16384, 64);
    fk_set_mode(1, FK_NEVER);
    memset(big, 0xab, sizeof(big));
    CHECK(usb_xfer(&u.mux_in, big, 16384, 10, &act) == ETIMEDOUT);
    CHECK(fk_pipe_last_len(u.mux_in.pipe) == 4096);
    fk_set_payload(data, sizeof(data));
    fk_complete_pipe(0x82, USBD_STATUS_CMP, 4096);
    rc = usb_xfer(&u.mux_in, big, 16384, 10, &act);   /* the same size as the call that submitted it */
    CHECK(rc == 0);
    CHECK(act == 4096);   /* all of what the stack delivered, not less */
    CHECK(memcmp(big, data, 4096) == 0);
    CHECK(canary_ok(big, 4096, sizeof(big)));
    CHECK(fk_pipe_io(u.mux_in.pipe) == 1);
    /* a second one, now completed for a caller with a smaller buffer: bounded by that buffer */
    CHECK(usb_xfer(&u.mux_in, big, 16384, 10, &act) == ETIMEDOUT);
    fk_complete_pipe(0x82, USBD_STATUS_CMP, 4096);
    memset(small, 0xab, sizeof(small));
    rc = usb_xfer(&u.mux_in, small, 2048, 10, &act);
    CHECK(rc == 0);
    CHECK(act == 2048);
    CHECK(memcmp(small, data, 2048) == 0);
    CHECK(canary_ok(small, 2048, sizeof(small)));
    usb_close(&u);
}

static void* odd_reader(void* a)
{
    unsigned char b[16];
    unsigned act = 0;
    usb_xfer((struct usb_pipe*)a, b, 16, 5000, &act);
    return 0;
}

/* The log of an odd completion status (PR #144) stays silent for the abort that usb_close itself makes, and still
 * speaks
 * for another odd status. Regression. */
static void sc_odd_status_silent_for_close(void)
{
    struct usb u;
    pthread_t t;
    unsigned char b[16];
    unsigned act = 0, before, i;
    x_open(&u);
    pipe_setup_link(&u.mux_in, 0x82, 1, 64, 512);
    pipe_setup_link(&u.ncm_in, 0x81, 1, 64, 512);
    fk_set_mode(1, FK_NEVER);
    CHECK(usb_xfer(&u.mux_in, b, 16, 10, &act) == ETIMEDOUT);
    fk_set_payload((const unsigned char*)"12345", 5);
    fk_complete_pipe(0x82, 0x02000005u, 5);   /* an odd status, bytes in */
    CHECK(usb_xfer(&u.mux_in, b, 16, 10, &act) == 0);
    CHECK(act == 5);
    CHECK(logged_n("a transfer ended with status 02000005, 5 bytes moved") == 1);
    before = logged_n("a transfer ended with status");
    CHECK(pthread_create(&t, 0, odd_reader, &u.ncm_in) == 0);
    for (i = 0; i < 200 && fk_pipe_io(u.ncm_in.pipe) < 1; ++i)
        usleep(5000);
    usleep(50000);   /* the reader is waiting for its completion */
    usb_close(&u);   /* aborts it: its status is aborted (0a000000) */
    pthread_join(t, 0);
    CHECK(fk_pipe_aborts(u.ncm_in.pipe) >= 1);
    CHECK(logged_n("a transfer ended with status") == before);   /* nothing logged for the close's own abort */
}

/* ---- scenario table and runner ---- */

struct scen {
    const char* name;
    void (*fn)(void);
};

static const struct scen g_scen[] = {
    {"close: submission racing close (fix 4)", sc_submit_racing_close},
    {"close: timeout abort racing close (fix 4)", sc_timeout_abort_racing_close},
    {"read: delayed completion reaches the next call (regression)", sc_delayed_completion},
    {"read: pending IN transfer is reused, not submitted again (regression)", sc_pending_in_reuse},
    {"close: missing completion, policy kept and reported (regression)", sc_missing_completion},
    {"sync: completion inside usbd_io and usbd_abort_pipe (regression)", sc_sync_completion},
    {"write: failed submission (regression)", sc_failed_submission},
    {"write: failed abort, outstanding OUT refused at once (fix 5)", sc_failed_abort_outstanding},
    {"write: new payload after the previous completion (fix 5)", sc_new_payload_after_completion},
    {"write: new payload after the previous completion, iPhone gone (fix 5)", sc_new_payload_after_unplug},
    {"bounds: IN copy and actual count bounded by n and size (fix 5)", sc_buffer_bounds},
    {"close: half-open struct and a second close (regression)", sc_close_half_open},
    {"read: the full-speed clamp is applied at submission (regression)", sc_fs_clamp},
    {"read: a pending full-speed read is delivered whole, bounded by the caller (fix 5)", sc_fs_pending_read_whole},
    {"log: odd status not logged for usb_close's own abort (regression)", sc_odd_status_silent_for_close},
};

#define NSCEN (sizeof(g_scen) / sizeof(g_scen[0]))

static int child(const struct scen* s, int fd)
{
    int res[2];
    g_name = s->name;
    alarm(90);
    fk_reset();   /* before any fake setup: it sets up the barrier condvar (CLOCK_MONOTONIC) the race hooks wait on */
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
    const char* only = getenv("XFER_ONLY");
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
    printf("xfer: %u scenarios, %u passed, %u failed; checks: %u passed, %u failed\n", (unsigned)NSCEN, scen_ok,
           scen_bad, checks_ok, checks_bad);
    return scen_bad ? 1 : 0;
}
