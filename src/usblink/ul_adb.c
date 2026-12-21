/* ul_adb: ADB host protocol and the stream relay for the USB link. See ul_adb.h.
 * Protocol reference: AOSP packages/modules/adb/protocol.txt (CNXN, AUTH, OPEN, OKAY, WRTE, CLSE; one unacknowledged
 * WRTE per stream and direction; checksums optional from version 0x01000001, still sent here for older phones).
 */
#include "ul_adb.h"

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/types.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <time.h>
#include <unistd.h>

#define A_CNXN 0x4e584e43u
#define A_AUTH 0x48545541u
#define A_OPEN 0x4e45504fu
#define A_OKAY 0x59414b4fu
#define A_CLSE 0x45534c43u
#define A_WRTE 0x45545257u
#define A_STLS 0x534c5453u
#define A_VERSION 0x01000001u
#define AUTH_TOKEN 1u
#define AUTH_SIGNATURE 2u
#define AUTH_RSAPUBLICKEY 3u
#define MAX_IN (1u << 20)  /* the largest payload accepted from the phone before CNXN settles the size */
#define EV_LINK_LOST 0u
#define EV_PROTOCOL 1u

typedef unsigned int u32;

struct msg {
    u32 cmd, arg0, arg1, len;
    unsigned char* data;
    struct msg* next;
};

enum { S_FREE, S_OPENING, S_IDLE, S_PIPE };

struct stream {
    int state;
    u32 local, remote;
    int fd;
    int can_send;                 /* the phone acknowledged our last WRTE */
    unsigned char* out;           /* to the phone */
    unsigned out_len;
    unsigned char* in;            /* from the phone, not yet taken by sshd */
    unsigned in_len, in_off;
    int ack_due;                  /* OKAY owed to the phone once in[] is drained */
    char cmd[32];
    unsigned cmd_len;
    long long since;
};

struct kl {
    const ul_transport* t;
    const ul_config* c;
    pthread_mutex_t lock;
    struct msg *head, *tail;
    int wake[2];
    int reader_done;
    unsigned maxdata;
    struct stream s[UL_MAX_STREAMS];
    u32 next_id;
    long long next_open;
    unsigned refused;
    int failed;                   /* a write failed: UL_LINK_LOST */
};

static long long now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static void say(struct kl* k, const char* fmt, ...)
{
    char line[200];
    va_list ap;
    if (!k->c->log) return;
    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    k->c->log(k->c->status_ctx, line);
}

static void status(struct kl* k, const char* state)
{
    unsigned i, n = 0;
    for (i = 0; i < UL_MAX_STREAMS; ++i) n += k->s[i].state == S_PIPE;
    if (k->c->status) k->c->status(k->c->status_ctx, state, n);
}

unsigned ul_adb_checksum(const unsigned char* data, unsigned len)
{
    unsigned sum = 0, i;
    for (i = 0; i < len; ++i) sum += data[i];
    return sum;
}

static void put32(unsigned char* p, u32 v)
{
    p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8); p[2] = (unsigned char)(v >> 16); p[3] = (unsigned char)(v >> 24);
}

static u32 get32(const unsigned char* p)
{
    return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}

static int send_msg(struct kl* k, u32 cmd, u32 arg0, u32 arg1, const void* data, unsigned len)
{
    unsigned char h[24];
    if (k->failed) return -1;
    put32(h, cmd); put32(h + 4, arg0); put32(h + 8, arg1); put32(h + 12, len);
    put32(h + 16, ul_adb_checksum((const unsigned char*)data, len)); put32(h + 20, cmd ^ 0xffffffffu);
    if (k->t->write(k->t->ctx, h, 24) || (len && k->t->write(k->t->ctx, (const unsigned char*)data, len))) {
        k->failed = 1;
        return -1;
    }
    return 0;
}

/* ---- reader thread ---------------------------------------------------------------------------------------------- */

static void post(struct kl* k, struct msg* m)
{
    char b = 1;
    pthread_mutex_lock(&k->lock);
    if (k->tail) k->tail->next = m; else k->head = m;
    k->tail = m;
    pthread_mutex_unlock(&k->lock);
    if (k->wake[1] >= 0) (void)write(k->wake[1], &b, 1);
}

static void post_event(struct kl* k, u32 what)
{
    struct msg* m = (struct msg*)calloc(1, sizeof(*m));
    if (!m) return;
    m->cmd = what;
    post(k, m);
}

static int read_exact(struct kl* k, unsigned char* buf, unsigned n)
{
    unsigned have = 0, got;
    while (have < n) {
        got = 0;
        if (k->t->read(k->t->ctx, buf + have, n - have, &got) || got > n - have) return -1;
        have += got;  /* a zero-length packet between messages is skipped */
    }
    return 0;
}

static void* reader(void* arg)
{
    struct kl* k = (struct kl*)arg;
    for (;;) {
        unsigned char h[24];
        struct msg* m;
        if (read_exact(k, h, 24)) { post_event(k, EV_LINK_LOST); break; }
        if ((get32(h) ^ 0xffffffffu) != get32(h + 20) || get32(h + 12) > MAX_IN) { post_event(k, EV_PROTOCOL); break; }
        m = (struct msg*)calloc(1, sizeof(*m));
        if (!m) { post_event(k, EV_PROTOCOL); break; }
        m->cmd = get32(h); m->arg0 = get32(h + 4); m->arg1 = get32(h + 8); m->len = get32(h + 12);
        m->data = (unsigned char*)malloc(m->len + 1);
        if (!m->data) { free(m); post_event(k, EV_PROTOCOL); break; }
        if (m->len && read_exact(k, m->data, m->len)) { free(m->data); free(m); post_event(k, EV_LINK_LOST); break; }
        m->data[m->len] = 0;
        post(k, m);
    }
    pthread_mutex_lock(&k->lock);
    k->reader_done = 1;
    pthread_mutex_unlock(&k->lock);
    return NULL;
}

static struct msg* pop(struct kl* k)
{
    struct msg* m;
    pthread_mutex_lock(&k->lock);
    m = k->head;
    if (m) { k->head = m->next; if (!k->head) k->tail = NULL; }
    pthread_mutex_unlock(&k->lock);
    return m;
}

/* ---- streams ---------------------------------------------------------------------------------------------------- */

static struct stream* by_local(struct kl* k, u32 id)
{
    unsigned i;
    for (i = 0; i < UL_MAX_STREAMS; ++i)
        if (k->s[i].state != S_FREE && k->s[i].local == id) return &k->s[i];
    return NULL;
}

static void release(struct stream* s)
{
    if (s->fd >= 0) close(s->fd);
    free(s->out); free(s->in);
    memset(s, 0, sizeof(*s));
    s->fd = -1;
    s->state = S_FREE;
}

static void close_stream(struct kl* k, struct stream* s, const char* why)
{
    if (s->state != S_OPENING && s->remote) send_msg(k, A_CLSE, s->local, s->remote, NULL, 0);
    if (s->state == S_PIPE) say(k, "stream %u closed: %s", (unsigned)s->local, why);
    release(s);
    status(k, "online");
}

/* Sends what is waiting for the phone, at most one WRTE in flight. A payload that is a multiple of 64 bytes would
 * end on a full USB packet and need a zero-length packet; one byte is held back for the next WRTE instead. */
static void pump(struct kl* k, struct stream* s)
{
    unsigned n;
    if (!s->can_send || !s->out_len || s->state == S_OPENING) return;
    n = s->out_len < k->maxdata ? s->out_len : k->maxdata;
    if (n > 1 && n % 64 == 0) --n;
    if (send_msg(k, A_WRTE, s->local, s->remote, s->out, n)) return;
    s->can_send = 0;
    memmove(s->out, s->out + n, s->out_len - n);
    s->out_len -= n;
}

static int queue_out(struct kl* k, struct stream* s, const char* text)
{
    unsigned n = (unsigned)strlen(text);
    if (s->out_len + n > UL_MAX_DATA) return -1;
    memcpy(s->out + s->out_len, text, n);
    s->out_len += n;
    pump(k, s);
    return 0;
}

static void open_standby(struct kl* k)
{
    unsigned i, spare = 0;
    char service[32];
    struct stream* f = NULL;
    for (i = 0; i < UL_MAX_STREAMS; ++i) {
        if (k->s[i].state == S_FREE) { if (!f) f = &k->s[i]; continue; }
        if (k->s[i].state == S_OPENING || k->s[i].state == S_IDLE) ++spare;
    }
    if (spare >= 2 || !f || now_ms() < k->next_open) return;
    memset(f, 0, sizeof(*f));
    f->fd = -1;
    f->out = (unsigned char*)malloc(UL_MAX_DATA);
    if (!f->out) return;
    f->state = S_OPENING;
    f->local = ++k->next_id;
    f->since = now_ms();
    snprintf(service, sizeof(service), "tcp:%u", (unsigned)k->c->phone_port);
    send_msg(k, A_OPEN, f->local, 0, service, (unsigned)strlen(service) + 1);
}

static int connect_ssh(struct kl* k)
{
    struct sockaddr_in a;
    int fd = socket(AF_INET, SOCK_STREAM, 0), flags;
    if (fd < 0) return -1;
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_port = htons(k->c->ssh_port);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (connect(fd, (struct sockaddr*)&a, sizeof(a))) { close(fd); return -1; }
    flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0) { close(fd); return -1; }
    return fd;
}

/* Writes in[] to sshd; the OKAY that lets the phone send more goes out only once all of it is taken. */
static void drain_in(struct kl* k, struct stream* s)
{
    while (s->in_off < s->in_len) {
        ssize_t w = write(s->fd, s->in + s->in_off, s->in_len - s->in_off);
        if (w < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) return;
            close_stream(k, s, "sshd write failed");
            return;
        }
        s->in_off += (unsigned)w;
    }
    s->in_len = s->in_off = 0;
    if (s->ack_due) { s->ack_due = 0; send_msg(k, A_OKAY, s->local, s->remote, NULL, 0); }
}

static void take_data(struct kl* k, struct stream* s, const unsigned char* data, unsigned len)
{
    unsigned char* grown;
    if (s->in_len + len > MAX_IN) { close_stream(k, s, "too much data"); return; }
    grown = (unsigned char*)realloc(s->in, s->in_len + len);
    if (!grown) { close_stream(k, s, "out of memory"); return; }
    s->in = grown;
    memcpy(s->in + s->in_len, data, len);
    s->in_len += len;
    s->ack_due = 1;
    drain_in(k, s);
}

static void on_write(struct kl* k, struct stream* s, const unsigned char* data, unsigned len)
{
    char* nl;
    unsigned used;
    if (s->state == S_PIPE) { take_data(k, s, data, len); return; }
    /* idle: a command line from the phone tool */
    if (s->cmd_len + len >= sizeof(s->cmd)) { close_stream(k, s, "command too long"); return; }
    memcpy(s->cmd + s->cmd_len, data, len);
    s->cmd_len += len;
    s->cmd[s->cmd_len] = 0;
    nl = strchr(s->cmd, '\n');
    if (!nl) { send_msg(k, A_OKAY, s->local, s->remote, NULL, 0); return; }
    used = (unsigned)(nl - s->cmd) + 1;
    if (used != 4 || memcmp(s->cmd, "SSH\n", 4)) { close_stream(k, s, "unknown command"); return; }
    s->fd = connect_ssh(k);
    if (s->fd < 0) { say(k, "sshd refused the connection (errno %d)", errno); close_stream(k, s, "no sshd"); return; }
    s->state = S_PIPE;
    say(k, "stream %u: SSH", (unsigned)s->local);
    status(k, "online");
    queue_out(k, s, "OK\n");
    if (s->cmd_len > used) take_data(k, s, (const unsigned char*)s->cmd + used, s->cmd_len - used);
    else send_msg(k, A_OKAY, s->local, s->remote, NULL, 0);
    s->cmd_len = 0;
}

static void read_ssh(struct kl* k, struct stream* s)
{
    ssize_t r = read(s->fd, s->out + s->out_len, k->maxdata - s->out_len);
    if (r == 0) { close_stream(k, s, "sshd ended"); return; }
    if (r < 0) {
        if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) close_stream(k, s, "sshd read failed");
        return;
    }
    s->out_len += (unsigned)r;
    pump(k, s);
}

/* ---- the session ------------------------------------------------------------------------------------------------ */

enum { P_CONNECT, P_SIGNED, P_APPROVE, P_ONLINE };

static void reset_streams(struct kl* k)
{
    unsigned i;
    for (i = 0; i < UL_MAX_STREAMS; ++i) if (k->s[i].state != S_FREE) release(&k->s[i]);
}

int ul_adb_run(const ul_transport* t, const ul_config* c)
{
    struct kl k;
    pthread_t thread;
    int phase = P_CONNECT, result = UL_INTERNAL, done = 0, polling;
    long long deadline;
    unsigned i;
    static const char banner[] = "host::";

    memset(&k, 0, sizeof(k));
    k.t = t; k.c = c; k.maxdata = 4096; k.wake[0] = k.wake[1] = -1;
    for (i = 0; i < UL_MAX_STREAMS; ++i) { k.s[i].fd = -1; k.s[i].state = S_FREE; }
    pthread_mutex_init(&k.lock, NULL);
    polling = socketpair(AF_UNIX, SOCK_STREAM, 0, k.wake) != 0;
    if (polling) k.wake[0] = k.wake[1] = -1;
    else for (i = 0; i < 2; ++i) fcntl(k.wake[i], F_SETFL, fcntl(k.wake[i], F_GETFL, 0) | O_NONBLOCK);
    if (pthread_create(&thread, NULL, reader, &k)) {
        if (!polling) { close(k.wake[0]); close(k.wake[1]); }
        pthread_mutex_destroy(&k.lock);
        return UL_INTERNAL;
    }
    status(&k, "connecting");
    send_msg(&k, A_CNXN, A_VERSION, UL_MAX_DATA, banner, sizeof(banner));
    deadline = now_ms() + 10000;

    while (!done) {
        fd_set rd, wr;
        struct timeval tv;
        int top = -1;
        struct msg* m;
        if (k.failed) { result = UL_LINK_LOST; break; }
        if (!c->keep_running(c->keep_ctx)) { result = UL_STOPPED; break; }
        FD_ZERO(&rd); FD_ZERO(&wr);
        if (k.wake[0] >= 0) { FD_SET(k.wake[0], &rd); top = k.wake[0]; }
        for (i = 0; i < UL_MAX_STREAMS; ++i) {
            struct stream* s = &k.s[i];
            if (s->state != S_PIPE || s->fd < 0) continue;
            if (s->in_len) FD_SET(s->fd, &wr);
            else if (s->can_send && s->out_len < k.maxdata) FD_SET(s->fd, &rd);
            if (s->fd > top) top = s->fd;
        }
        tv.tv_sec = 0; tv.tv_usec = polling ? 20000 : 250000;
        if (select(top + 1, &rd, &wr, NULL, &tv) < 0 && errno != EINTR) { result = UL_INTERNAL; break; }
        if (k.wake[0] >= 0 && FD_ISSET(k.wake[0], &rd)) { char b[64]; while (read(k.wake[0], b, sizeof(b)) > 0) {} }

        while (!done && (m = pop(&k)) != NULL) {
            struct stream* s;
            switch (m->cmd) {
            case EV_LINK_LOST: result = UL_LINK_LOST; done = 1; break;
            case EV_PROTOCOL: result = UL_PROTOCOL; done = 1; say(&k, "not ADB data from the phone"); break;
            case A_AUTH:
                if (phase == P_ONLINE || m->arg0 != AUTH_TOKEN) break;
                if (m->len != 20) { result = UL_PROTOCOL; done = 1; say(&k, "AUTH token of %u bytes", (unsigned)m->len); break; }
                if (phase == P_CONNECT) {
                    unsigned char sig[UL_RSA_MAX_WORDS * 4];
                    if (ul_rsa_sign_token(c->key, m->data, sig)) { result = UL_INTERNAL; done = 1; break; }
                    send_msg(&k, A_AUTH, AUTH_SIGNATURE, 0, sig, c->key->words * 4);
                    phase = P_SIGNED;
                    deadline = now_ms() + 10000;
                } else if (phase == P_SIGNED) {
                    /* the key is not (yet) allowed: offer it once; the phone asks "Allow USB debugging?" */
                    send_msg(&k, A_AUTH, AUTH_RSAPUBLICKEY, 0, c->public_key, (unsigned)strlen(c->public_key) + 1);
                    phase = P_APPROVE;
                    deadline = now_ms() + c->approve_ms;
                    say(&k, "key offered: approve USB debugging on the phone");
                    status(&k, "approve_on_phone");
                }
                break;
            case A_CNXN:
                if (m->arg1 < 256) { result = UL_PROTOCOL; done = 1; break; }
                if (phase == P_ONLINE) { say(&k, "phone reconnected"); reset_streams(&k); }
                k.maxdata = m->arg1 < UL_MAX_DATA ? m->arg1 : UL_MAX_DATA;
                phase = P_ONLINE;
                k.next_open = 0;
                say(&k, "online: version %08x, max %u", (unsigned)m->arg0, k.maxdata);
                status(&k, "online");
                break;
            case A_STLS: result = UL_PROTOCOL; done = 1; say(&k, "phone asked for TLS"); break;
            case A_OKAY:
                if (phase != P_ONLINE) break;
                s = by_local(&k, m->arg1);
                if (!s) { if (m->arg0) send_msg(&k, A_CLSE, 0, m->arg0, NULL, 0); break; }
                if (s->state == S_OPENING) {
                    char hello[64];
                    s->remote = m->arg0;
                    s->state = S_IDLE;
                    s->can_send = 1;
                    k.refused = 0;
                    snprintf(hello, sizeof(hello), "%s %s\n", UL_GREETING, c->version);
                    queue_out(&k, s, hello);
                } else if (m->arg0 == s->remote) {
                    s->can_send = 1;
                    pump(&k, s);
                }
                break;
            case A_CLSE:
                if (phase != P_ONLINE) break;
                s = by_local(&k, m->arg1);
                if (!s) break;
                if (s->state == S_OPENING) {
                    /* the phone listener is absent: try again later, more slowly after many refusals */
                    if (!k.refused++) say(&k, "the phone listener refused standby stream");
                    k.next_open = now_ms() + (k.refused > 30 ? 3 * c->open_retry_ms : c->open_retry_ms);
                    release(s);
                } else {
                    s->remote = 0; /* the phone closed it: no CLSE back */
                    close_stream(&k, s, "phone closed");
                }
                break;
            case A_WRTE:
                if (phase != P_ONLINE) break;
                s = by_local(&k, m->arg1);
                if (!s || s->state == S_OPENING || m->arg0 != s->remote) {
                    if (m->arg0) send_msg(&k, A_CLSE, 0, m->arg0, NULL, 0);
                    break;
                }
                on_write(&k, s, m->data, m->len);
                break;
            default:
                say(&k, "ignored ADB command %08x", (unsigned)m->cmd);
                break;
            }
            free(m->data);
            free(m);
        }
        if (done) break;
        if (k.failed) { result = UL_LINK_LOST; break; }

        for (i = 0; i < UL_MAX_STREAMS; ++i) {
            struct stream* s = &k.s[i];
            if (s->state != S_PIPE || s->fd < 0) continue;
            if (s->in_len && FD_ISSET(s->fd, &wr)) drain_in(&k, s);
            else if (!s->in_len && FD_ISSET(s->fd, &rd)) read_ssh(&k, s);
        }
        if (phase != P_ONLINE && now_ms() > deadline) {
            result = phase == P_APPROVE ? UL_NOT_APPROVED : UL_NO_ANSWER;
            say(&k, phase == P_APPROVE ? "USB debugging was not approved in time" : "the phone did not answer");
            break;
        }
        if (phase == P_ONLINE) {
            long long now = now_ms();
            for (i = 0; i < UL_MAX_STREAMS; ++i)
                if (k.s[i].state == S_OPENING && now - k.s[i].since > 10000) {
                    release(&k.s[i]);
                    k.next_open = now + c->open_retry_ms;
                }
            open_standby(&k);
        }
    }

    for (i = 0; i < UL_MAX_STREAMS; ++i) {
        if (k.s[i].state == S_PIPE && result == UL_STOPPED) send_msg(&k, A_CLSE, k.s[i].local, k.s[i].remote, NULL, 0);
        if (k.s[i].state != S_FREE) release(&k.s[i]);
    }
    t->abort(t->ctx);
    pthread_join(thread, NULL);
    {
        struct msg* m;
        while ((m = pop(&k)) != NULL) { free(m->data); free(m); }
    }
    if (!polling) { close(k.wake[0]); close(k.wake[1]); }
    pthread_mutex_destroy(&k.lock);
    if (k.refused) say(&k, "session ending with the phone listener refusing standby streams");
    status(&k, "offline");
    return result;
}
