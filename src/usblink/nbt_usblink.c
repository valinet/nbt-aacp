/* nbt_usblink: USB link on the head unit.
 *
 * The helper idles until NbtAndroidAutoRT/usblink-on and a valid usblink.key exist. Then,
 * only while Android Auto is running (native_service reports state=running, kind=android), it attaches to the ADB
 * interface the phone shows next to Android Auto when USB debugging is on, and relays an SSH session to the head
 * unit's own sshd (ul_adb.h). It never touches interface 0 (Android Auto's, owned by oneplus_native), never resets the
 * device, sends no control requests and detaches as soon as Android Auto leaves "running", so the projection session
 * always comes first. Without the phone, the files or USB debugging it does nothing.
 *
 * Status: /fs/ram3/nbt-usblink.state (world readable), log /fs/ram3/nbt-usblink.log (64 KiB, one old copy).
 * Kill switch: NbtAndroidAutoRT/usblink-off (boot.sh then does not start it; a running copy goes idle).
 * Host test build (not __QNX__): the "USB" is a TCP connection to a fake adbd at 127.0.0.1:$UL_TEST_ADB_PORT.
 */
#include "ul_adb.h"

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <time.h>
#include <unistd.h>
#ifdef __QNX__
#include <sys/usbdi.h>
#endif

#define USBLINK_VERSION "1.0"

static char pkg[256] = "/var/opt/hmi/data/rw/NbtAndroidAutoRT";
static char ram[256] = "/fs/ram3";
static char aa_state[256] = "/fs/ram3/nbt-aa-state";
static unsigned short ssh_port = 22, phone_port = UL_PHONE_PORT;
#ifdef __QNX__
static int gate_aa = 1;
#else
static int gate_aa; /* host tests: only with UL_AA_STATE */
#endif

/* ---- small helpers ---------------------------------------------------------------------------------------------- */

static long long now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static void path(char* out, size_t size, const char* dir, const char* name) { snprintf(out, size, "%s/%s", dir, name); }

static int exists(const char* dir, const char* name)
{
    char p[300];
    struct stat st;
    path(p, sizeof(p), dir, name);
    return stat(p, &st) == 0;
}

static void klog(const char* fmt, ...)
{
    char p[300], old[300], stamp[32], line[256];
    struct stat st;
    time_t t = time(NULL);
    FILE* f;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    path(p, sizeof(p), ram, "nbt-usblink.log");
    if (stat(p, &st) == 0 && st.st_size > 65536) {
        path(old, sizeof(old), ram, "nbt-usblink.log.1");
        rename(p, old);
    }
    strftime(stamp, sizeof(stamp), "%H:%M:%S", localtime(&t));
    f = fopen(p, "a");
    if (!f) return;
    fprintf(f, "%s %s\n", stamp, line);
    fclose(f);
}

static char last_state[48];

static void write_state(const char* state, unsigned streams)
{
    char p[300], tmp[300];
    FILE* f;
    if (!strcmp(state, last_state) && !streams) return;
    if (strcmp(state, last_state)) klog("state %s", state);
    snprintf(last_state, sizeof(last_state), "%s", state);
    path(p, sizeof(p), ram, "nbt-usblink.state");
    path(tmp, sizeof(tmp), ram, "nbt-usblink.state.tmp");
    f = fopen(tmp, "w");
    if (!f) return;
    fprintf(f, "state=%s\nstreams=%u\nversion=%s\npid=%d\n", state, streams, USBLINK_VERSION, (int)getpid());
    fclose(f);
    chmod(tmp, 0644);
    rename(tmp, p);
}

static void on_status(void* ctx, const char* state, unsigned streams)
{
    if (!strcmp(state, "online")) *(int*)ctx = 1;
    write_state(state, streams);
}
static void on_log(void* ctx, const char* line) { (void)ctx; klog("%s", line); }

static int enabled(void) { return exists(pkg, "usblink-on") && !exists(pkg, "usblink-off") && !exists(pkg, "disabled"); }

/* Android Auto is up: native_service's world-readable state, rewritten every 2 s, says running and android. */
static int aa_running(void)
{
    char buf[256];
    struct stat st;
    int fd, n;
    if (stat(aa_state, &st) || time(NULL) - st.st_mtime > 10) return 0;
    fd = open(aa_state, O_RDONLY);
    if (fd < 0) return 0;
    n = (int)read(fd, buf, sizeof(buf) - 1);
    close(fd);
    if (n <= 0) return 0;
    buf[n] = 0;
    return !strncmp(buf, "state=running\n", sizeof("state=running\n") - 1) && strstr(buf, "\nkind=android\n");
}

static ul_rsa_key key;
static char public_key[1200];
static time_t key_mtime;
static int key_ok;

static int load_key(void)
{
    char p[300], text[4096];
    struct stat st;
    FILE* f;
    size_t n;
    path(p, sizeof(p), pkg, "usblink.key");
    if (stat(p, &st)) { key_ok = 0; return 0; }
    if (key_ok && st.st_mtime == key_mtime) return 1;
    key_ok = 0;
    key_mtime = st.st_mtime;
    f = fopen(p, "r");
    if (!f) return 0;
    n = fread(text, 1, sizeof(text) - 1, f);
    fclose(f);
    text[n] = 0;
    key_ok = ul_rsa_load(text, &key, public_key, sizeof(public_key)) == 0;
    memset(text, 0, sizeof(text));
    klog(key_ok ? "key loaded (%u bits)" : "key file refused", key.words * 32);
    return key_ok;
}

/* keep_running for a session: switched on and Android Auto still running (2 s grace for one missed report) */
static long long aa_lost_at;
static const char* stop_reason;
static int keep_running(void* ctx)
{
    static long long checked;
    static int ok = 1;
    long long now = now_ms();
    (void)ctx;
    if (now - checked < 500) return ok;
    checked = now;
    if (!enabled()) { stop_reason = "switched off"; return ok = 0; }
    if (gate_aa && !aa_running()) {
        if (!aa_lost_at) aa_lost_at = now;
        if (now - aa_lost_at > 2000) { stop_reason = "Android Auto stopped"; return ok = 0; }
    } else aa_lost_at = 0;
    return ok = 1;
}

/* ---- transports ------------------------------------------------------------------------------------------------- */

#ifdef __QNX__
struct completion { pthread_mutex_t mutex; pthread_cond_t cond; int done; _Uint32t status, actual; };

static void completed(struct usbd_urb* urb, struct usbd_pipe* pipe, void* context)
{
    struct completion* c = (struct completion*)context;
    (void)pipe;
    pthread_mutex_lock(&c->mutex);
    usbd_urb_status(urb, &c->status, &c->actual);
    c->done = 1;
    pthread_cond_signal(&c->cond);
    pthread_mutex_unlock(&c->mutex);
}

static int await_ms(struct completion* c, unsigned ms)
{
    struct timespec dl;
    int rc = 0, done;
    clock_gettime(CLOCK_REALTIME, &dl);
    dl.tv_sec += ms / 1000;
    dl.tv_nsec += (long)(ms % 1000) * 1000000L;
    if (dl.tv_nsec >= 1000000000L) { ++dl.tv_sec; dl.tv_nsec -= 1000000000L; }
    pthread_mutex_lock(&c->mutex);
    while (!c->done && (!rc || rc == EINTR)) rc = pthread_cond_timedwait(&c->cond, &c->mutex, &dl);
    done = c->done;
    pthread_mutex_unlock(&c->mutex);
    return done;
}

struct usb {
    struct usbd_device* device;
    struct usbd_pipe *in, *out;
    struct usbd_urb *urb_in, *urb_out;
    unsigned char *buf_in, *buf_out;
    unsigned max_packet;
    volatile int aborting;
};

static int usb_out(struct usb* u, unsigned len)
{
    struct completion c;
    int rc;
    memset(&c, 0, sizeof(c));
    pthread_mutex_init(&c.mutex, NULL); pthread_cond_init(&c.cond, NULL);
    rc = usbd_setup_bulk(u->urb_out, URB_DIR_OUT, u->buf_out, len);
    if (rc == EOK) rc = usbd_io(u->urb_out, u->out, completed, &c, 5000);
    if (rc == EOK && !await_ms(&c, 6000)) {
        usbd_abort_pipe(u->out);
        if (!await_ms(&c, 2000)) {
            /* the USB stack still references c and the buffers: end the process rather than reuse them (the service then
             * uses Wi-Fi or Ethernet; the next iDrive start runs a new copy) */
            klog("a USB write could not be aborted: exiting");
            write_state("stopped_usb_stuck", 0);
            _exit(6);
        }
        rc = ETIMEDOUT;
    }
    pthread_cond_destroy(&c.cond); pthread_mutex_destroy(&c.mutex);
    if (rc != EOK || (c.status & USBD_URB_STATUS_MASK) != USBD_STATUS_CMP || c.actual != len) return -1;
    return 0;
}

static int usb_write(void* ctx, const unsigned char* buf, unsigned len)
{
    struct usb* u = (struct usb*)ctx;
    if (len > UL_MAX_DATA) return -1;
    memcpy(u->buf_out, buf, len);
    if (usb_out(u, len)) return -1;
    /* a transfer ending on a full packet needs a zero-length packet so the phone's read completes */
    if (len && u->max_packet && len % u->max_packet == 0 && usb_out(u, 0)) return -1;
    return 0;
}

static int usb_read(void* ctx, unsigned char* buf, unsigned len, unsigned* got)
{
    struct usb* u = (struct usb*)ctx;
    struct completion c;
    int rc;
    if (u->aborting) return -1;
    if (len > UL_MAX_DATA) len = UL_MAX_DATA;
    memset(&c, 0, sizeof(c));
    pthread_mutex_init(&c.mutex, NULL); pthread_cond_init(&c.cond, NULL);
    rc = usbd_setup_bulk(u->urb_in, URB_DIR_IN | URB_SHORT_XFER_OK, u->buf_in, len);
    if (rc == EOK) rc = usbd_io(u->urb_in, u->in, completed, &c, USBD_TIME_INFINITY);
    if (rc == EOK) {
        pthread_mutex_lock(&c.mutex);
        while (!c.done) pthread_cond_wait(&c.cond, &c.mutex);
        pthread_mutex_unlock(&c.mutex);
    }
    pthread_cond_destroy(&c.cond); pthread_mutex_destroy(&c.mutex);
    if (rc != EOK || (c.status & USBD_URB_STATUS_MASK) != USBD_STATUS_CMP || c.actual > len) return -1;
    memcpy(buf, u->buf_in, c.actual);
    *got = c.actual;
    return 0;
}

static void usb_abort(void* ctx)
{
    struct usb* u = (struct usb*)ctx;
    u->aborting = 1;
    if (u->in) usbd_abort_pipe(u->in);
}

/* Phones in accessory + ADB mode (18d1:2d01); interface 0 is Android Auto's and never recorded. */
#define MAX_CANDIDATES 4
static pthread_mutex_t usb_lock = PTHREAD_MUTEX_INITIALIZER;
static usbd_device_instance_t candidates[MAX_CANDIDATES];
static int candidate_count;
static unsigned usb_epoch; /* changes when such a phone is plugged in or removed */

static void inserted(struct usbd_connection* conn, usbd_device_instance_t* d)
{
    (void)conn;
    if (d->ident.vendor != 0x18d1 || d->ident.device != 0x2d01 || d->iface == 0) return;
    pthread_mutex_lock(&usb_lock);
    if (candidate_count < MAX_CANDIDATES) candidates[candidate_count++] = *d;
    ++usb_epoch;
    pthread_mutex_unlock(&usb_lock);
}

static void removed(struct usbd_connection* conn, usbd_device_instance_t* d)
{
    int i;
    (void)conn;
    pthread_mutex_lock(&usb_lock);
    for (i = 0; i < candidate_count; ) {
        if (candidates[i].path == d->path && candidates[i].devno == d->devno && candidates[i].generation == d->generation)
            candidates[i] = candidates[--candidate_count];
        else ++i;
    }
    ++usb_epoch;
    pthread_mutex_unlock(&usb_lock);
}

static struct usbd_connection* connection;

static int usb_start(void)
{
    usbd_connect_parm_t params;
    usbd_funcs_t funcs;
    usbd_device_ident_t ident;
    int rc;
    memset(&params, 0, sizeof(params)); memset(&funcs, 0, sizeof(funcs)); memset(&ident, 0, sizeof(ident));
    ident.vendor = 0x18d1; ident.device = 0x2d01;
    ident.dclass = ident.subclass = ident.protocol = USBD_CONNECT_WILDCARD;
    funcs.nentries = _USBDI_NFUNCS; funcs.insertion = inserted; funcs.removal = removed;
    params.vusb = USB_VERSION; params.vusbd = USBD_VERSION; params.ident = &ident; params.funcs = &funcs;
    params.connect_wait = 1;
    rc = usbd_connect(&params, &connection);
    if (rc != EOK) { connection = NULL; klog("usbd_connect failed: %d", rc); return -1; }
    return 0;
}

static unsigned epoch(void)
{
    unsigned e;
    pthread_mutex_lock(&usb_lock); e = usb_epoch; pthread_mutex_unlock(&usb_lock);
    return e;
}

static void forget(const usbd_device_instance_t* d)
{
    int i;
    pthread_mutex_lock(&usb_lock);
    for (i = 0; i < candidate_count; ++i)
        if (candidates[i].path == d->path && candidates[i].devno == d->devno && candidates[i].iface == d->iface &&
            candidates[i].generation == d->generation) { candidates[i] = candidates[--candidate_count]; break; }
    pthread_mutex_unlock(&usb_lock);
}

static void usb_close(struct usb* u)
{
    if (u->urb_in) usbd_free_urb(u->urb_in);
    if (u->urb_out) usbd_free_urb(u->urb_out);
    if (u->buf_in) usbd_free(u->buf_in);
    if (u->buf_out) usbd_free(u->buf_out);
    if (u->in) usbd_close_pipe(u->in);
    if (u->out) usbd_close_pipe(u->out);
    if (u->device) usbd_detach(u->device);
    memset(u, 0, sizeof(*u));
}

/* Attaches to the phone's ADB interface. 1: ready; 0: nothing to attach to; -1: failed. */
static int usb_open(struct usb* u)
{
    usbd_device_instance_t inst;
    struct usbd_desc_node *node = NULL, *ep = NULL;
    usbd_interface_descriptor_t* id;
    usbd_descriptors_t *ed, *bin = NULL, *bout = NULL;
    int i, rc, count;
    memset(u, 0, sizeof(*u));
    pthread_mutex_lock(&usb_lock);
    count = candidate_count;
    if (count == 1) inst = candidates[0];
    pthread_mutex_unlock(&usb_lock);
    if (count != 1) return 0;
    rc = usbd_attach(connection, &inst, 0, &u->device);
    if (rc != EOK) { u->device = NULL; klog("attach to interface %u refused: %d", inst.iface, rc); return -1; }
    id = usbd_interface_descriptor(u->device, inst.config, inst.iface, inst.alternate, &node);
    if (!id || id->bInterfaceClass != 0xff || id->bInterfaceSubClass != 0x42 || id->bInterfaceProtocol != 0x01) {
        klog("interface %u is not ADB", inst.iface);
        usbd_detach(u->device); u->device = NULL;
        forget(&inst);
        return 0;
    }
    for (i = 0; (ed = usbd_parse_descriptors(u->device, node, USB_DESC_ENDPOINT, i, &ep)) != NULL; ++i) {
        if ((ed->endpoint.bmAttributes & 3) != USB_ATTRIB_BULK) continue;
        if (ed->endpoint.bEndpointAddress & USB_ENDPOINT_IN) bin = ed; else bout = ed;
    }
    if (!bin || !bout) { klog("ADB interface without bulk endpoints"); usb_close(u); forget(&inst); return 0; }
    u->max_packet = bout->endpoint.wMaxPacketSize & 0x7ff;
    if (usbd_open_pipe(u->device, bin, &u->in) != EOK) { u->in = NULL; usb_close(u); return -1; }
    if (usbd_open_pipe(u->device, bout, &u->out) != EOK) { u->out = NULL; usb_close(u); return -1; }
    u->urb_in = usbd_alloc_urb(NULL); u->urb_out = usbd_alloc_urb(NULL);
    u->buf_in = (unsigned char*)usbd_alloc(UL_MAX_DATA); u->buf_out = (unsigned char*)usbd_alloc(UL_MAX_DATA);
    if (!u->urb_in || !u->urb_out || !u->buf_in || !u->buf_out) { usb_close(u); return -1; }
    klog("attached to ADB interface %u (bus %u device %u, packet %u)", inst.iface, inst.path, inst.devno, u->max_packet);
    return 1;
}
#else
/* host tests: TCP to a fake adbd */
struct usb { int fd; };

static int usb_write(void* ctx, const unsigned char* buf, unsigned len)
{
    struct usb* u = (struct usb*)ctx;
    while (len) {
        ssize_t w = send(u->fd, buf, len, 0);
        if (w <= 0) return -1;
        buf += w; len -= (unsigned)w;
    }
    return 0;
}

static int usb_read(void* ctx, unsigned char* buf, unsigned len, unsigned* got)
{
    struct usb* u = (struct usb*)ctx;
    ssize_t r = recv(u->fd, buf, len, 0);
    if (r <= 0) return -1;
    *got = (unsigned)r;
    return 0;
}

static void usb_abort(void* ctx) { shutdown(((struct usb*)ctx)->fd, SHUT_RDWR); }

static int usb_start(void) { return 0; }
static unsigned epoch(void) { return 0; }

static int usb_open(struct usb* u)
{
    struct sockaddr_in a;
    const char* port = getenv("UL_TEST_ADB_PORT");
    u->fd = socket(AF_INET, SOCK_STREAM, 0);
    if (u->fd < 0 || !port) return -1;
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_port = htons((unsigned short)atoi(port));
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (connect(u->fd, (struct sockaddr*)&a, sizeof(a))) { close(u->fd); u->fd = -1; return 0; }
    return 1;
}

static void usb_close(struct usb* u) { if (u->fd >= 0) close(u->fd); u->fd = -1; }
#endif

/* ---- main loop -------------------------------------------------------------------------------------------------- */

static void env_text(char* out, size_t size, const char* name)
{
    const char* v = getenv(name);
    if (v && *v) snprintf(out, size, "%s", v);
}

static int single_instance(void)
{
    char p[300], buf[32];
    FILE* f;
    path(p, sizeof(p), ram, "nbt-usblink.pid");
    f = fopen(p, "r");
    if (f) {
        int pid = 0;
        if (fgets(buf, sizeof(buf), f)) pid = atoi(buf);
        fclose(f);
        if (pid > 0 && pid != (int)getpid() && kill(pid, 0) == 0) return 0;
    }
    f = fopen(p, "w");
    if (f) { fprintf(f, "%d\n", (int)getpid()); fclose(f); }
    return 1;
}

static const char* session_reason(int result)
{
    switch (result) {
    case UL_STOPPED: return stop_reason ? stop_reason : "stopped";
    case UL_LINK_LOST: return "ADB transport lost";
    case UL_PROTOCOL: return "ADB protocol error";
    case UL_NOT_APPROVED: return "ADB authorization not approved";
    case UL_NO_ANSWER: return "ADB phone did not answer";
    case UL_INTERNAL: return "ADB internal error";
    default: return "unknown";
    }
}

int main(int argc, char** argv)
{
    long long ready_since = 0, wait_until = 0;
    unsigned wait_epoch = 0, retry = 0;
    static const unsigned retry_ms[] = {2000, 5000, 10000, 30000};
    int once = argc > 1 && !strcmp(argv[1], "--once"); /* host tests: one session, then exit */
    signal(SIGPIPE, SIG_IGN);
    env_text(pkg, sizeof(pkg), "UL_PKG");
    env_text(ram, sizeof(ram), "UL_RAM");
    if (getenv("UL_AA_STATE")) gate_aa = 1;
    env_text(aa_state, sizeof(aa_state), "UL_AA_STATE");
    if (getenv("UL_SSH_PORT")) ssh_port = (unsigned short)atoi(getenv("UL_SSH_PORT"));
    if (getenv("UL_PHONE_PORT")) phone_port = (unsigned short)atoi(getenv("UL_PHONE_PORT"));
    if (!single_instance()) { fprintf(stderr, "nbt_usblink already running\n"); return 0; }
#ifdef __QNX__
    {   /* below the projection programs: the relay only matters when SSH uses it */
        struct sched_param sp;
        int policy;
        if (pthread_getschedparam(pthread_self(), &policy, &sp) == 0 && sp.sched_priority > 9) {
            sp.sched_priority = 9;
            pthread_setschedparam(pthread_self(), policy, &sp);
        }
    }
#endif
    klog("nbt_usblink %s started (pid %d)", USBLINK_VERSION, (int)getpid());
    write_state("starting", 0);
    if (usb_start()) { write_state("no_usb_stack", 0); return 1; }

    for (;;) {
        struct usb u;
        ul_transport t;
        ul_config c;
        int r, opened, online = 0;
        unsigned session_epoch;
        if (!enabled()) { write_state("off", 0); ready_since = 0; sleep(3); continue; }
        if (!load_key()) { write_state("no_key", 0); sleep(5); continue; }
        if (gate_aa) {
            if (!aa_running()) { write_state("waiting_for_android_auto", 0); ready_since = 0; sleep(1); continue; }
            if (!ready_since) ready_since = now_ms();
            if (now_ms() - ready_since < 3000) { sleep(1); continue; } /* Android Auto settled first */
        }
        if (wait_until && now_ms() < wait_until && epoch() == wait_epoch) { sleep(1); continue; }
        wait_until = 0;
        session_epoch = epoch();
        opened = usb_open(&u);
        if (opened <= 0) {
            write_state(opened == 0 ? "no_adb_interface" : "attach_failed", 0);
            if (opened < 0) { wait_until = now_ms() + 30000; wait_epoch = session_epoch; }
            if (once) return 2;
            sleep(2);
            continue;
        }
        memset(&t, 0, sizeof(t));
        t.ctx = &u; t.write = usb_write; t.read = usb_read; t.abort = usb_abort;
        memset(&c, 0, sizeof(c));
        c.key = &key; c.public_key = public_key; c.phone_port = phone_port; c.ssh_port = ssh_port;
        c.version = USBLINK_VERSION; c.approve_ms = getenv("UL_APPROVE_MS") ? (unsigned)atoi(getenv("UL_APPROVE_MS")) : 120000;
        c.open_retry_ms = 1500;
        c.keep_running = keep_running; c.status = on_status; c.log = on_log;
        c.status_ctx = &online;
        aa_lost_at = 0;
        stop_reason = NULL;
        r = ul_adb_run(&t, &c);
        usb_close(&u);
        klog("session ended: %s (%d)%s", session_reason(r), r,
             epoch() != session_epoch ? "; USB device changed or removed" : "");
        if (online) retry = 0;
        wait_epoch = session_epoch;
        switch (r) {
        case UL_NOT_APPROVED:   /* do not ask again and again: wait for a replug or ten minutes */
            write_state("not_approved", 0);
            wait_until = now_ms() + 600000;
            break;
        case UL_PROTOCOL: case UL_NO_ANSWER: case UL_INTERNAL:
            write_state("adb_error", 0);
            wait_until = now_ms() + retry_ms[retry];
            klog("ADB retry in %u ms", retry_ms[retry]);
            if (retry + 1 < sizeof(retry_ms) / sizeof(retry_ms[0])) ++retry;
            break;
        default:
            write_state("offline", 0);
            break;
        }
        if (once) return r;
        sleep(1);
    }
}
