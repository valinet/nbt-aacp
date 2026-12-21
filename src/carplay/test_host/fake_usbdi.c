/* nbt_carplay host test: a scriptable pretend USB stack, for the lifecycle and transfer tests.
 * SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 the NBT Android Auto contributors
 * Host test only; never part of a build for the car. Stand-in for the QNX usbdi calls that cp_usb.c makes
 * (declarations: test_usb_stub/sys/usbdi.h, which the tests find with -Isrc/carplay/test_usb_stub). The tests declare
 * the fk_* API and the FK_* / FKA_* values themselves; keep those enums in step with the ones below.
 *
 * Models: the instances the stack reports (insertion and removal callbacks, on the thread that made the call: from
 * usbd_connect, usbd_select_config, the CarPlay vendor request); configuration 2 (the iPhone), configuration 6 once the
 * vendor request 0x52 was answered (multiplexor, NCM control and data), configuration 1 as an NCM bridge board; the NCM
 * class requests; transfers that complete at once, stay with the stack until aborted or completed by the test, or fail
 * at submission; barriers and one-shot or per-call hooks for a test's orderings; call counters.
 *
 * Not modelled: io-usb, timers, the EHCI controller, the cable, real timing.
 *
 * What the tests assume about QNX usbdi (none of it verified against the QNX headers or on the car):
 *  - a completion callback runs on some thread; when a transfer ends at once it runs synchronously inside usbd_io or
 *    usbd_abort_pipe, before those return (the fake does that);
 *  - usbd_io returns at once; a transfer submitted without a time limit ends only when it completes or is aborted;
 *  - usbd_abort_pipe ends the pipe's transfer through its completion: at once (FKA_NOW), after a delay (FKA_LATE), or
 *    not at all (FKA_NEVER); its return value is the abort's own result;
 *  - a completion the stack delivers late is the test's call (fk_complete_pipe), never the fake's own;
 *  - insertion and removal callbacks run on the calling thread; a removal is reported for an instance the stack knows;
 *  - a transfer submitted after usbd_disconnect is recorded (fk_io_after_disconnect) and not refused.
 * Status values and timing numbers are host placeholders.
 */
#include <errno.h>
#include <pthread.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <sys/usbdi.h>
#include <time.h>
#include <unistd.h>
#include "cp_clock.h"

enum { FK_OK, FK_NEVER, FK_ERR };             /* a transfer: completes at once / stays with the stack / fails at once */
enum { FKA_NOW, FKA_LATE, FKA_NEVER };        /* an abort ends the transfer at once / after a delay / not at all */

#define FK_ROUNDS 4
#define FK_SELS 4
#define FK_LIST 8
#define FK_BARS 8
#define FK_BAR_CONNECT 0                      /* signalled by every usbd_connect (the tests may wait for it) */
#define FK_ABORTED 0x0a000000u                /* placeholder: status of an aborted transfer */
#define FK_ERR_DEFAULT 0x02000005u            /* placeholder: status of a failed transfer */
#define FK_OUT_KEEP 64                        /* bytes of the last OUT payload kept for fk_last_out */
#define NODE_IF 1
#define KIND_VENDOR 1
#define KIND_BULK 2
#define KIND_INTR 3

void fk_barrier_signal(unsigned id);

struct usbd_connection {
    int round;
    int dead;
    usbd_funcs_t* funcs;
};

struct usbd_device {
    usbd_device_instance_t inst;
};

struct usbd_pipe {
    unsigned char addr;
    int control;
    unsigned io, aborts, last_len;   /* last_len: the length of the last transfer submitted on the pipe */
    struct usbd_urb* pend;
};

struct usbd_urb {
    unsigned flags, req;
    int kind;
    void* buf;
    _Uint32t len, status, actual;
    int pending;
    void (*cb)(struct usbd_urb*, struct usbd_pipe*, void*);
    void* arg;
    struct usbd_pipe* pipe;
};

struct usbd_desc_node {
    int kind;
    unsigned cfg, ifc, alt;
};

/* ---- descriptor fixture ---- */

struct fk_if {
    unsigned cfg, ifc, alt;
    unsigned char cls, sub, proto, neps;
    unsigned char attr[2], addr[2];
    usbd_interface_descriptor_t desc;
    usbd_descriptors_t ep[2];
};

static struct fk_if fk_ifs[] = {
    {2, 0, 0, 0xff, 0x00, 0x00, 0, {0, 0}, {0, 0}, {0}, {{{0}}}},          /* iPhone configuration 2: vendor */
    {2, 1, 0, 0xff, 0x00, 0x00, 0, {0, 0}, {0, 0}, {0}, {{{0}}}},
    {2, 2, 0, 0xff, 0x00, 0x00, 0, {0, 0}, {0, 0}, {0}, {{{0}}}},
    {6, 0, 0, 0x06, 0x01, 0x01, 0, {0, 0}, {0, 0}, {0}, {{{0}}}},          /* configuration 6: PTP */
    {6, 1, 0, 0xff, 0xfe, 0x02, 2, {2, 2}, {0x82, 0x02}, {0}, {{{0}}}},    /* multiplexor: bulk IN, OUT */
    {6, 2, 0, 0xff, 0xff, 0x00, 0, {0, 0}, {0, 0}, {0}, {{{0}}}},          /* Apple Mobile Device */
    {6, 3, 0, 0x02, 0x0d, 0x00, 1, {3, 0}, {0x83, 0}, {0}, {{{0}}}},       /* NCM control: interrupt IN */
    {6, 4, 0, 0x0a, 0x00, 0x00, 0, {0, 0}, {0, 0}, {0}, {{{0}}}},          /* NCM data, alternate 0 */
    {6, 4, 1, 0x0a, 0x00, 0x00, 2, {2, 2}, {0x81, 0x01}, {0}, {{{0}}}},    /* NCM data, alternate 1: bulk */
    {1, 0, 0, 0x02, 0x0d, 0x00, 1, {3, 0}, {0x83, 0}, {0}, {{{0}}}},       /* bridge board: NCM control */
    {1, 1, 0, 0x0a, 0x00, 0x00, 0, {0, 0}, {0, 0}, {0}, {{{0}}}},          /* bridge: NCM data, alternate 0 */
    {1, 1, 1, 0x0a, 0x00, 0x00, 2, {2, 2}, {0x81, 0x01}, {0}, {{{0}}}},    /* bridge: NCM data, alternate 1 */
};

static usbd_descriptors_t fk_devdesc;
static usbd_configuration_descriptor_t fk_cfgdesc;
/* wMaxPacketSize of the bulk endpoints: 512 high speed, 64 full speed (fk_set_packet) */
static unsigned fk_packet = 512;
/* CDC Ethernet functional descriptor of configuration 6's NCM control: iMACAddress = string 4 */
static unsigned char fk_cdc[13] = {13, 0x24, 0x0f, 4, 0, 0, 0, 0, 0, 0, 0, 0, 0};
static int fk_inited;

static void fk_init(void)
{
    unsigned i, j;
    if (fk_inited)
        return;
    fk_inited = 1;
    fk_devdesc.generic.bLength = 18;
    fk_devdesc.generic.bDescriptorType = USB_DESC_DEVICE;
    fk_cfgdesc.bLength = 9;
    fk_cfgdesc.bDescriptorType = 2;
    for (i = 0; i < sizeof(fk_ifs) / sizeof(fk_ifs[0]); ++i) {
        struct fk_if* f = &fk_ifs[i];
        f->desc.bLength = 9;
        f->desc.bDescriptorType = 4;
        f->desc.bInterfaceClass = f->cls;
        f->desc.bInterfaceSubClass = f->sub;
        f->desc.bInterfaceProtocol = f->proto;
        for (j = 0; j < 2; ++j) {
            f->ep[j].endpoint.bLength = 7;
            f->ep[j].endpoint.bDescriptorType = USB_DESC_ENDPOINT;
            f->ep[j].endpoint.bmAttributes = f->attr[j];
            f->ep[j].endpoint.bEndpointAddress = f->addr[j];
            f->ep[j].endpoint.wMaxPacketSize = (unsigned short)(f->attr[j] == 2 ? fk_packet : 64);
        }
    }
}

static int fk_find(unsigned cfg, unsigned ifc, unsigned alt)
{
    unsigned i;
    for (i = 0; i < sizeof(fk_ifs) / sizeof(fk_ifs[0]); ++i)
        if (fk_ifs[i].cfg == cfg && fk_ifs[i].ifc == ifc && fk_ifs[i].alt == alt)
            return (int)i;
    return -1;
}

/* ---- scripted state; fk_m guards all of it (the test sets most of it before its threads start) ---- */

static usbd_device_instance_t fk_round[FK_ROUNDS][FK_LIST];
static unsigned fk_round_n[FK_ROUNDS];
static usbd_device_instance_t fk_rm[FK_LIST];        /* removed again right after round 0 is reported */
static unsigned fk_rm_n;
static usbd_device_instance_t fk_sel[FK_SELS][FK_LIST];
static unsigned fk_sel_n[FK_SELS];
static usbd_device_instance_t fk_post[FK_LIST];
static unsigned fk_post_n;
static int fk_carplay_on;
static int fk_mode[2];                               /* [0] OUT, [1] IN */
static _Uint32t fk_err_status;
static unsigned char fk_payload[20000];
static unsigned fk_payload_n;
static int fk_act_on[2];                             /* [0] OUT, [1] IN: report fk_act[] as the actual count */
static unsigned fk_act[2];
static int fk_submit_err;                            /* the next fk_submit_err_n submissions fail with this */
static unsigned fk_submit_err_n;
static int fk_remove_on_select;
static int fk_abort_mode, fk_abort_rc;
static unsigned fk_abort_delay_ms, fk_sync_delay_ms;
static struct {
    int set, mode, rc;
    unsigned ms;
} fk_pa[256];                                        /* per endpoint address: its own abort behaviour */
static unsigned fk_pend_now, fk_pend_at_disc, fk_io_after_disc, fk_abort_after_disc;
static unsigned fk_out_n;
static unsigned char fk_out_last[FK_OUT_KEEP];
static unsigned fk_out_last_n;
static struct usbd_pipe* fk_pipes[64];
static unsigned fk_npipes;
static usbd_device_instance_t fk_att[32];
static unsigned fk_natt;
static unsigned char fk_hook_addr;
static void (*fk_hook)(void*);                       /* one-shot: before the next async submission on fk_hook_addr */
static void* fk_hook_arg;
static void (*fk_sync_hook)(void*);                  /* one-shot: before the next synchronous request */
static void* fk_sync_hook_arg;
/* one-shot: before the next usbd_select_config delivers its instances */
static void (*fk_select_hook)(void*);
static void* fk_select_hook_arg;
static void (*fk_abort_hook)(void*);                 /* one-shot: at the start of the next usbd_abort_pipe */
static void* fk_abort_hook_arg;
static void (*fk_attach_hook)(void*, const usbd_device_instance_t*);   /* every usbd_attach */
static void* fk_attach_hook_arg;
static int fk_marked;                                /* after fk_mark_after_return: calls into the fake are counted */
static unsigned fk_after_mark;
/* usbd_connect fails with ENODEV at this call (1-based; 0: never) */
static unsigned fk_connect_calls, fk_connect_fail_at;
static struct usbd_connection* fk_conn;             /* the current connection */
static struct usbd_device* fk_dev;                   /* the last attached device */
static struct usbd_desc_node fk_nodes[64];
static unsigned fk_node_i;
static unsigned n_connect, n_disconnect, n_abort, n_sync, n_async, n_selects;
static int fk_bar[FK_BARS];
static pthread_mutex_t fk_m = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t fk_bm = PTHREAD_MUTEX_INITIALIZER;   /* the barriers */
static pthread_cond_t fk_bc;                         /* CLOCK_MONOTONIC: set up in fk_reset */

/* a call into the fake from a thread that the test considers finished is counted (fk_calls_after_mark) */
static void touch(void)
{
    pthread_mutex_lock(&fk_m);
    if (fk_marked)
        ++fk_after_mark;
    pthread_mutex_unlock(&fk_m);
}

/* fk_m held */
static void set_packet(unsigned packet)
{
    unsigned i, j;
    fk_packet = packet;
    for (i = 0; i < sizeof(fk_ifs) / sizeof(fk_ifs[0]); ++i)
        for (j = 0; j < 2; ++j)
            if (fk_ifs[i].attr[j] == 2)
                fk_ifs[i].ep[j].endpoint.wMaxPacketSize = (unsigned short)packet;
}

static struct usbd_desc_node* fk_node(int kind, unsigned cfg, unsigned ifc, unsigned alt)
{
    struct usbd_desc_node* n = &fk_nodes[fk_node_i++ % 64];
    n->kind = kind;
    n->cfg = cfg;
    n->ifc = ifc;
    n->alt = alt;
    return n;
}

static int fk_cfg_exists(unsigned cfg)
{
    return cfg == 1 || cfg == 2 || (cfg == 6 && fk_carplay_on);
}

static struct usbd_connection* conn_now(void)
{
    struct usbd_connection* c;
    pthread_mutex_lock(&fk_m);
    c = fk_conn;
    pthread_mutex_unlock(&fk_m);
    return c;
}

/* the instances of a list through the connection's insertion callback, on the calling thread */
static void deliver(struct usbd_connection* c, const usbd_device_instance_t* list, unsigned n)
{
    unsigned i;
    usbd_funcs_t* f;
    int dead;
    if (!c)
        return;
    pthread_mutex_lock(&fk_m);
    f = c->funcs;
    dead = c->dead;
    pthread_mutex_unlock(&fk_m);
    if (dead || !f || !f->insertion)
        return;
    for (i = 0; i < n; ++i) {
        usbd_device_instance_t inst = list[i];
        f->insertion(c, &inst);
    }
}

/* a removal through the current connection's removal callback (not after its disconnect) */
static void deliver_removal(const usbd_device_instance_t* inst)
{
    usbd_device_instance_t copy;
    struct usbd_connection* c;
    usbd_funcs_t* f;
    int dead;
    pthread_mutex_lock(&fk_m);
    c = fk_conn;
    f = c ? c->funcs : 0;
    dead = c ? c->dead : 1;
    pthread_mutex_unlock(&fk_m);
    if (dead || !f || !f->removal)
        return;
    copy = *inst;
    f->removal(c, &copy);
}

/* the transfer ends; the callback runs without fk_m held, as the stack's own thread would call it */
static void complete(struct usbd_urb* u, _Uint32t status, _Uint32t actual)
{
    struct usbd_pipe* p = u->pipe;
    pthread_mutex_lock(&fk_m);
    u->status = status;
    u->actual = actual;
    if (u->pending && fk_pend_now)
        --fk_pend_now;
    u->pending = 0;
    if (p && p->pend == u)
        p->pend = 0;
    pthread_mutex_unlock(&fk_m);
    if (u->cb)
        u->cb(u, p, u->arg);
}

/* the IN payload the stack would have written into the buffer */
static void copy_in(struct usbd_urb* u)
{
    const unsigned k = u->len < fk_payload_n ? u->len : fk_payload_n;
    if (k)
        memcpy(u->buf, fk_payload, k);
}

/* an immediate completion: IN gets the scripted payload, OUT moves all of its bytes; the actual count may be
 * overridden */
static void finish_now(struct usbd_urb* u, int in, int on, unsigned override)
{
    unsigned actual = u->len;
    if (in) {
        copy_in(u);
        actual = u->len < fk_payload_n ? u->len : fk_payload_n;
    }
    if (on)
        actual = override;
    complete(u, USBD_STATUS_CMP, actual);
}

struct late {
    struct usbd_urb* u;
    struct usbd_pipe* p;
    unsigned ms;
};

static void* late_abort(void* arg)
{
    struct late* l = (struct late*)arg;
    int still;
    usleep(l->ms * 1000);
    pthread_mutex_lock(&fk_m);
    still = l->p->pend == l->u;
    pthread_mutex_unlock(&fk_m);
    if (still)
        complete(l->u, FK_ABORTED, 0);
    free(l);
    return 0;
}

/* ---- usbdi entry points ---- */

int usbd_connect(usbd_connect_parm_t* parm, struct usbd_connection** out)
{
    struct usbd_connection* c;
    int r;
    touch();
    fk_init();
    pthread_mutex_lock(&fk_m);
    if (fk_connect_fail_at && ++fk_connect_calls == fk_connect_fail_at) {
        pthread_mutex_unlock(&fk_m);
        return ENODEV;   /* a failed connection is not counted, nor does it take a round of instances */
    }
    pthread_mutex_unlock(&fk_m);
    c = calloc(1, sizeof(*c));
    if (!c)
        return ENOMEM;
    pthread_mutex_lock(&fk_m);
    r = (int)n_connect;
    ++n_connect;
    c->round = r;
    c->funcs = parm ? parm->funcs : 0;
    fk_conn = c;
    pthread_mutex_unlock(&fk_m);
    *out = c;
    fk_barrier_signal(FK_BAR_CONNECT);
    if (r < FK_ROUNDS)
        deliver(c, fk_round[r], fk_round_n[r]);
    if (r == 0) {
        unsigned i;
        for (i = 0; i < fk_rm_n; ++i)
            deliver_removal(&fk_rm[i]);
    }
    return EOK;
}

int usbd_disconnect(struct usbd_connection* conn)
{
    touch();
    pthread_mutex_lock(&fk_m);
    ++n_disconnect;
    if (conn)
        conn->dead = 1;
    fk_pend_at_disc = fk_pend_now;
    pthread_mutex_unlock(&fk_m);
    return EOK;
}

int usbd_attach(struct usbd_connection* conn, usbd_device_instance_t* inst, size_t extra, struct usbd_device** out)
{
    struct usbd_device* d;
    void (*hook)(void*, const usbd_device_instance_t*);
    void* harg;
    (void)conn;
    (void)extra;
    touch();
    d = calloc(1, sizeof(*d));
    if (!d)
        return ENOMEM;
    d->inst = *inst;
    pthread_mutex_lock(&fk_m);
    fk_dev = d;
    if (fk_natt < sizeof(fk_att) / sizeof(fk_att[0]))
        fk_att[fk_natt++] = *inst;
    hook = fk_attach_hook;
    harg = fk_attach_hook_arg;
    pthread_mutex_unlock(&fk_m);
    if (hook)
        hook(harg, inst);   /* a test may stop the program here, on the thread that is attaching */
    *out = d;
    return EOK;
}

int usbd_detach(struct usbd_device* dev)
{
    (void)dev;
    touch();
    return EOK;
}

usbd_descriptors_t* usbd_parse_descriptors(struct usbd_device* dev, struct usbd_desc_node* node, _Uint8t type,
                                           int index, struct usbd_desc_node** out)
{
    int i;
    (void)dev;
    fk_init();
    if (type == USB_DESC_DEVICE) {
        if (index)
            return 0;
        *out = fk_node(0, 0, 0, 0);
        return &fk_devdesc;
    }
    if (!node || node->kind != NODE_IF)
        return 0;
    if (type == USB_DESC_ENDPOINT) {
        i = fk_find(node->cfg, node->ifc, node->alt);
        if (i < 0 || index < 0 || (unsigned)index >= fk_ifs[i].neps)
            return 0;
        *out = node;
        return &fk_ifs[i].ep[index];
    }
    if (type == 0x24) {   /* the CDC functional descriptor: only configuration 6's NCM control has one */
        if (index || node->cfg != 6 || node->ifc != 3)
            return 0;
        *out = node;
        return (usbd_descriptors_t*)(void*)fk_cdc;
    }
    return 0;
}

usbd_configuration_descriptor_t* usbd_configuration_descriptor(struct usbd_device* dev, _Uint8t cfg,
                                                               struct usbd_desc_node** out)
{
    (void)dev;
    fk_init();
    if (!fk_cfg_exists(cfg))
        return 0;
    *out = fk_node(0, cfg, 0, 0);
    return &fk_cfgdesc;
}

usbd_interface_descriptor_t* usbd_interface_descriptor(struct usbd_device* dev, _Uint8t cfg, _Uint8t ifc, _Uint8t alt,
                                                       struct usbd_desc_node** out)
{
    int i;
    (void)dev;
    fk_init();
    if (!fk_cfg_exists(cfg))
        return 0;
    i = fk_find(cfg, ifc, alt);
    if (i < 0)
        return 0;
    *out = fk_node(NODE_IF, cfg, ifc, alt);
    return &fk_ifs[i].desc;
}

char* usbd_string(struct usbd_device* dev, _Uint8t index, int langid)
{
    static char mac[] = "02aabbccddee";   /* the NCM function's MAC address (placeholder) */
    (void)dev;
    (void)langid;
    if (index == 4)
        return mac;
    return 0;
}

int usbd_open_pipe(struct usbd_device* dev, usbd_descriptors_t* d, struct usbd_pipe** out)
{
    struct usbd_pipe* p;
    (void)dev;
    touch();
    p = calloc(1, sizeof(*p));
    if (!p)
        return ENOMEM;
    p->addr = d->endpoint.bEndpointAddress;
    p->control = d->generic.bDescriptorType == USB_DESC_DEVICE;
    pthread_mutex_lock(&fk_m);
    if (!p->control && fk_npipes < sizeof(fk_pipes) / sizeof(fk_pipes[0]))
        fk_pipes[fk_npipes++] = p;
    pthread_mutex_unlock(&fk_m);
    *out = p;
    return EOK;
}

int usbd_close_pipe(struct usbd_pipe* pipe)
{
    (void)pipe;   /* not freed: the test may still hold it */
    touch();
    return EOK;
}

/* a synchronous (callback-less) request: the vendor requests cp_usb.c makes */
static int fk_sync(struct usbd_urb* u, int* post)
{
    unsigned char* b = (unsigned char*)u->buf;
    static const unsigned char ntb[28] = {
        28, 0,                  /* wLength */
        0x03, 0x00,             /* NTB16 and NTB32 */
        0x00, 0x40, 0x00, 0x00, /* dwNtbInMaxSize 16384 */
        0x04, 0x00,             /* in divisor */
        0x00, 0x00,             /* in remainder */
        0x04, 0x00,             /* in alignment */
        0x00, 0x00,             /* reserved */
        0x00, 0x40, 0x00, 0x00, /* dwNtbOutMaxSize 16384 */
        0x04, 0x00,             /* out divisor */
        0x00, 0x00,             /* out remainder */
        0x04, 0x00,             /* out alignment */
        0x01, 0x00              /* datagrams */
    };
    u->status = 0;
    if (u->kind != KIND_VENDOR)
        return EIO;
    switch (u->req) {
    case 0x52:   /* the CarPlay request: the iPhone re-connects with configuration 6 */
        if (!fk_carplay_on) {
            fk_carplay_on = 1;
            *post = 1;
        }
        if (u->len && b)
            b[0] = 0;
        u->actual = u->len;
        break;
    case 0x80: { /* GET_NTB_PARAMETERS */
        const unsigned k = u->len < 28 ? u->len : 28;
        memcpy(b, ntb, k);
        u->actual = k;
        break;
    }
    default:     /* SET_NTB_FORMAT, SET_NTB_INPUT_SIZE, ...: accepted */
        u->actual = u->len;
        break;
    }
    return EOK;
}

int usbd_setup_vendor(struct usbd_urb* urb, _Uint32t flags, _Uint16t request, _Uint16t rtype, _Uint16t value,
                      _Uint16t index, void* buf, _Uint32t len)
{
    (void)rtype;
    (void)value;
    (void)index;
    urb->kind = KIND_VENDOR;
    urb->flags = flags;
    urb->req = request;
    urb->buf = buf;
    urb->len = len;
    return EOK;
}

int usbd_setup_bulk(struct usbd_urb* urb, _Uint32t flags, void* buf, _Uint32t len)
{
    urb->kind = KIND_BULK;
    urb->flags = flags;
    urb->buf = buf;
    urb->len = len;
    return EOK;
}

int usbd_setup_interrupt(struct usbd_urb* urb, _Uint32t flags, void* buf, _Uint32t len)
{
    urb->kind = KIND_INTR;
    urb->flags = flags;
    urb->buf = buf;
    urb->len = len;
    return EOK;
}

int usbd_io(struct usbd_urb* urb, struct usbd_pipe* pipe, usbd_cbf_t cb, void* arg, _Uint32t timeout)
{
    int in, mode, rc = EOK, post = 0, on = 0;
    unsigned act = 0, delay = 0;
    void (*hook)(void*) = 0;
    void* harg = 0;
    (void)timeout;
    touch();
    pthread_mutex_lock(&fk_m);
    urb->pipe = pipe;
    ++pipe->io;
    pipe->last_len = urb->len;
    if (!cb) {   /* synchronous: returns when the request is done */
        struct usbd_connection* c;
        ++n_sync;
        hook = fk_sync_hook;
        harg = fk_sync_hook_arg;
        fk_sync_hook = 0;
        delay = fk_sync_delay_ms;
        pthread_mutex_unlock(&fk_m);
        if (hook)
            hook(harg);   /* a test may stop the program here, on the thread that makes the request */
        if (delay)
            usleep(delay * 1000);
        pthread_mutex_lock(&fk_m);
        rc = fk_sync(urb, &post);
        c = fk_conn;
        pthread_mutex_unlock(&fk_m);
        if (post)
            deliver(c, fk_post, fk_post_n);
        return rc;
    }
    ++n_async;
    urb->cb = cb;
    urb->arg = arg;
    in = (urb->flags & URB_DIR_IN) != 0;
    mode = fk_mode[in ? 1 : 0];
    on = fk_act_on[in ? 1 : 0];
    act = fk_act[in ? 1 : 0];
    if (fk_hook && fk_hook_addr == pipe->addr) {
        hook = fk_hook;
        harg = fk_hook_arg;
        fk_hook = 0;
    }
    if (fk_submit_err_n) {   /* the stack refuses the submission: nothing is queued */
        --fk_submit_err_n;
        rc = fk_submit_err;
    }
    pthread_mutex_unlock(&fk_m);
    if (hook)
        /* a test's interleaving: runs between the caller's checks and the transfer being with the stack */
        hook(harg);
    if (rc)
        return rc;
    pthread_mutex_lock(&fk_m);
    if (fk_conn && fk_conn->dead)   /* a transfer handed to the stack after the connection ended */
        ++fk_io_after_disc;
    if (!in) {
        const unsigned k = urb->len < FK_OUT_KEEP ? urb->len : FK_OUT_KEEP;
        memcpy(fk_out_last, urb->buf, k);
        fk_out_last_n = k;
        ++fk_out_n;
    }
    if (mode == FK_NEVER) {   /* stays with the stack until aborted or completed by the test */
        urb->pending = 1;
        pipe->pend = urb;
        ++fk_pend_now;
        pthread_mutex_unlock(&fk_m);
        return EOK;
    }
    pthread_mutex_unlock(&fk_m);
    if (mode == FK_ERR) {
        complete(urb, fk_err_status, 0);
        return EOK;
    }
    finish_now(urb, in, on, act);
    return EOK;
}

int usbd_urb_status(struct usbd_urb* urb, _Uint32t* status, _Uint32t* actual)
{
    if (status)
        *status = urb->status;
    if (actual)
        *actual = urb->actual;
    return EOK;
}

int usbd_abort_pipe(struct usbd_pipe* pipe)
{
    struct usbd_urb* pend;
    int mode, rc;
    unsigned ms;
    void (*hook)(void*);
    void* harg;
    touch();
    pthread_mutex_lock(&fk_m);
    hook = fk_abort_hook;
    harg = fk_abort_hook_arg;
    fk_abort_hook = 0;
    pthread_mutex_unlock(&fk_m);
    if (hook)
        hook(harg);   /* a test's interleaving: before the abort takes effect */
    pthread_mutex_lock(&fk_m);
    ++n_abort;
    ++pipe->aborts;
    if (fk_conn && fk_conn->dead)
        ++fk_abort_after_disc;
    pend = pipe->pend;
    mode = fk_abort_mode;
    rc = fk_abort_rc;
    ms = fk_abort_delay_ms;
    if (fk_pa[pipe->addr].set) {
        mode = fk_pa[pipe->addr].mode;
        rc = fk_pa[pipe->addr].rc;
        ms = fk_pa[pipe->addr].ms;
    }
    pthread_mutex_unlock(&fk_m);
    if (pend && mode == FKA_NOW)
        complete(pend, FK_ABORTED, 0);
    else if (pend && mode == FKA_LATE) {
        struct late* l = (struct late*)malloc(sizeof(*l));
        pthread_t t;
        if (l) {
            l->u = pend;
            l->p = pipe;
            l->ms = ms;
            if (pthread_create(&t, 0, late_abort, l))
                free(l);
            else
                pthread_detach(t);
        }
    }
    return rc;
}

struct usbd_urb* usbd_alloc_urb(struct usbd_urb* link)
{
    (void)link;
    return calloc(1, sizeof(struct usbd_urb));
}

struct usbd_urb* usbd_free_urb(struct usbd_urb* urb)
{
    if (urb && !urb->pending)
        free(urb);
    return 0;
}

void* usbd_alloc(size_t size)
{
    return calloc(1, size ? size : 1);
}

void usbd_free(void* p)
{
    free(p);
}

int usbd_select_config(struct usbd_device* dev, _Uint8t cfg)
{
    unsigned idx;
    struct usbd_connection* c;
    usbd_device_instance_t inst;
    void (*hook)(void*) = 0;
    void* harg = 0;
    (void)cfg;
    touch();
    memset(&inst, 0, sizeof(inst));
    pthread_mutex_lock(&fk_m);
    idx = n_selects++;
    c = fk_conn;
    if (dev)
        inst = dev->inst;   /* the device the select is made on: its own instance is reported removed */
    hook = fk_select_hook;
    harg = fk_select_hook_arg;
    fk_select_hook = 0;
    pthread_mutex_unlock(&fk_m);
    if (hook)
        hook(harg);   /* a test may stop the program here, on the thread that selects the configuration */
    if (fk_remove_on_select && dev)
        deliver_removal(&inst);
    if (idx < FK_SELS)
        deliver(c, fk_sel[idx], fk_sel_n[idx]);
    return EOK;
}

int usbd_select_interface(struct usbd_device* dev, _Uint8t ifc, _Uint8t alt)
{
    (void)dev;
    (void)ifc;
    (void)alt;
    touch();
    return EOK;
}

/* ---- test API (declared in each test file) ---- */

/* wMaxPacketSize of every bulk endpoint from now on: 512 (high speed, the default) or 64 (a full-speed link) */
void fk_set_packet(unsigned packet)
{
    fk_init();
    pthread_mutex_lock(&fk_m);
    set_packet(packet);
    pthread_mutex_unlock(&fk_m);
}

/* the call (1-based, of usbd_connect) that fails with ENODEV; 0: none */
void fk_set_connect_fail(unsigned call)
{
    pthread_mutex_lock(&fk_m);
    fk_connect_fail_at = call;
    fk_connect_calls = 0;
    pthread_mutex_unlock(&fk_m);
}

/* the length the last transfer on this pipe was submitted with */
unsigned fk_pipe_last_len(struct usbd_pipe* p)
{
    unsigned v;
    pthread_mutex_lock(&fk_m);
    v = p->last_len;
    pthread_mutex_unlock(&fk_m);
    return v;
}

void fk_barrier_signal(unsigned id)
{
    pthread_mutex_lock(&fk_bm);
    fk_bar[id % FK_BARS] = 1;
    pthread_cond_broadcast(&fk_bc);
    pthread_mutex_unlock(&fk_bm);
}

/* 1 when the barrier was signalled, 0 when `ms` passed first */
int fk_barrier_wait(unsigned id, unsigned ms)
{
    struct timespec t;
    int r = 0, got;
    deadline_mono(&t, ms);
    pthread_mutex_lock(&fk_bm);
    while (!fk_bar[id % FK_BARS] && r != ETIMEDOUT)
        r = pthread_cond_timedwait(&fk_bc, &fk_bm, &t);
    got = fk_bar[id % FK_BARS];
    pthread_mutex_unlock(&fk_bm);
    return got;
}

void fk_reset(void)
{
    static int bc_ready;
    unsigned i;
    fk_init();
    if (!bc_ready) {
        cond_init_mono(&fk_bc);
        bc_ready = 1;
    }
    pthread_mutex_lock(&fk_bm);
    for (i = 0; i < FK_BARS; ++i)
        fk_bar[i] = 0;
    pthread_mutex_unlock(&fk_bm);
    pthread_mutex_lock(&fk_m);
    memset(fk_round, 0, sizeof(fk_round));
    memset(fk_round_n, 0, sizeof(fk_round_n));
    fk_rm_n = 0;
    memset(fk_sel, 0, sizeof(fk_sel));
    memset(fk_sel_n, 0, sizeof(fk_sel_n));
    memset(fk_post, 0, sizeof(fk_post));
    fk_post_n = 0;
    fk_carplay_on = 0;
    fk_mode[0] = fk_mode[1] = FK_OK;
    fk_err_status = FK_ERR_DEFAULT;
    fk_payload_n = 0;
    fk_act_on[0] = fk_act_on[1] = 0;
    fk_act[0] = fk_act[1] = 0;
    fk_submit_err = 0;
    fk_submit_err_n = 0;
    fk_remove_on_select = 0;
    n_connect = n_disconnect = n_abort = n_sync = n_async = n_selects = 0;
    fk_conn = 0;
    fk_dev = 0;
    fk_node_i = 0;
    fk_connect_calls = fk_connect_fail_at = 0;
    set_packet(512);
    memset(fk_pa, 0, sizeof(fk_pa));
    fk_abort_mode = FKA_NOW;
    fk_abort_rc = EOK;
    fk_abort_delay_ms = fk_sync_delay_ms = 0;
    fk_pend_now = fk_pend_at_disc = fk_io_after_disc = fk_abort_after_disc = 0;
    fk_out_n = 0;
    fk_out_last_n = 0;
    fk_npipes = fk_natt = 0;
    fk_hook = 0;
    fk_sync_hook = 0;
    fk_select_hook = 0;
    fk_abort_hook = 0;
    fk_attach_hook = 0;
    fk_marked = 0;
    fk_after_mark = 0;
    pthread_mutex_unlock(&fk_m);
}

void fk_set_round(unsigned round, const usbd_device_instance_t* insts, unsigned n)
{
    if (round < FK_ROUNDS && n <= FK_LIST) {
        pthread_mutex_lock(&fk_m);
        memcpy(fk_round[round], insts, n * sizeof(*insts));
        fk_round_n[round] = n;
        pthread_mutex_unlock(&fk_m);
    }
}

void fk_set_removals_after_round0(const usbd_device_instance_t* insts, unsigned n)
{
    if (n <= FK_LIST) {
        pthread_mutex_lock(&fk_m);
        memcpy(fk_rm, insts, n * sizeof(*insts));
        fk_rm_n = n;
        pthread_mutex_unlock(&fk_m);
    }
}

void fk_set_select(unsigned index, const usbd_device_instance_t* insts, unsigned n)
{
    if (index < FK_SELS && n <= FK_LIST) {
        pthread_mutex_lock(&fk_m);
        memcpy(fk_sel[index], insts, n * sizeof(*insts));
        fk_sel_n[index] = n;
        pthread_mutex_unlock(&fk_m);
    }
}

void fk_set_post_carplay(const usbd_device_instance_t* insts, unsigned n)
{
    if (n <= FK_LIST) {
        pthread_mutex_lock(&fk_m);
        memcpy(fk_post, insts, n * sizeof(*insts));
        fk_post_n = n;
        pthread_mutex_unlock(&fk_m);
    }
}

void fk_set_carplay_on(int on)
{
    pthread_mutex_lock(&fk_m);
    fk_carplay_on = on;
    pthread_mutex_unlock(&fk_m);
}

void fk_set_mode(int in, int mode)
{
    pthread_mutex_lock(&fk_m);
    fk_mode[in ? 1 : 0] = mode;
    pthread_mutex_unlock(&fk_m);
}

void fk_set_error_status(unsigned status)
{
    pthread_mutex_lock(&fk_m);
    fk_err_status = status;
    pthread_mutex_unlock(&fk_m);
}

void fk_set_payload(const unsigned char* p, unsigned n)
{
    if (n > sizeof(fk_payload))
        n = sizeof(fk_payload);
    pthread_mutex_lock(&fk_m);
    memcpy(fk_payload, p, n);
    fk_payload_n = n;
    pthread_mutex_unlock(&fk_m);
}

/* the actual count of every OUT (in = 0) or IN (in = 1) completion is `actual` instead of the bytes moved */
void fk_set_actual_override(int in, int on, unsigned actual)
{
    pthread_mutex_lock(&fk_m);
    fk_act_on[in ? 1 : 0] = on;
    fk_act[in ? 1 : 0] = actual;
    pthread_mutex_unlock(&fk_m);
}

/* the next `count` asynchronous submissions fail with `rc` (nothing is queued) */
void fk_set_submit_error(int rc, unsigned count)
{
    pthread_mutex_lock(&fk_m);
    fk_submit_err = rc;
    fk_submit_err_n = count;
    pthread_mutex_unlock(&fk_m);
}

void fk_set_remove_on_select(int on)
{
    pthread_mutex_lock(&fk_m);
    fk_remove_on_select = on;
    pthread_mutex_unlock(&fk_m);
}

void fk_set_sync_delay(unsigned ms)
{
    pthread_mutex_lock(&fk_m);
    fk_sync_delay_ms = ms;
    pthread_mutex_unlock(&fk_m);
}

void fk_set_sync_hook(void (*fn)(void*), void* arg)
{
    pthread_mutex_lock(&fk_m);
    fk_sync_hook = fn;
    fk_sync_hook_arg = arg;
    pthread_mutex_unlock(&fk_m);
}

/* one-shot: before the next usbd_select_config delivers its instances, fn runs (on the calling thread) */
void fk_set_select_hook(void (*fn)(void*), void* arg)
{
    pthread_mutex_lock(&fk_m);
    fk_select_hook = fn;
    fk_select_hook_arg = arg;
    pthread_mutex_unlock(&fk_m);
}

void fk_set_abort_hook(void (*fn)(void*), void* arg)
{
    pthread_mutex_lock(&fk_m);
    fk_abort_hook = fn;
    fk_abort_hook_arg = arg;
    pthread_mutex_unlock(&fk_m);
}

void fk_set_attach_hook(void (*fn)(void*, const usbd_device_instance_t*), void* arg)
{
    pthread_mutex_lock(&fk_m);
    fk_attach_hook = fn;
    fk_attach_hook_arg = arg;
    pthread_mutex_unlock(&fk_m);
}

/* one-shot: when the next asynchronous transfer is submitted on the pipe with this endpoint address, fn runs first */
void fk_set_io_hook(unsigned char addr, void (*fn)(void*), void* arg)
{
    pthread_mutex_lock(&fk_m);
    fk_hook_addr = addr;
    fk_hook = fn;
    fk_hook_arg = arg;
    pthread_mutex_unlock(&fk_m);
}

/* abort behaviour of one endpoint address (overrides fk_set_abort for that pipe) */
void fk_set_pipe_abort(unsigned char addr, int mode, int rc, unsigned delay_ms)
{
    pthread_mutex_lock(&fk_m);
    fk_pa[addr].set = 1;
    fk_pa[addr].mode = mode;
    fk_pa[addr].rc = rc;
    fk_pa[addr].ms = delay_ms;
    pthread_mutex_unlock(&fk_m);
}

void fk_set_abort(int mode, int rc, unsigned delay_ms)
{
    pthread_mutex_lock(&fk_m);
    fk_abort_mode = mode;
    fk_abort_rc = rc;
    fk_abort_delay_ms = delay_ms;
    pthread_mutex_unlock(&fk_m);
}

/* the stack reports a removal / an insertion now (on the calling thread, through the current connection) */
void fk_remove_instance(const usbd_device_instance_t* inst)
{
    deliver_removal(inst);
}

void fk_insert_instance(const usbd_device_instance_t* inst)
{
    deliver(conn_now(), inst, 1);
}

struct usbd_pipe* fk_make_pipe(unsigned char addr)
{
    struct usbd_pipe* p = calloc(1, sizeof(*p));
    if (p) {
        p->addr = addr;
        pthread_mutex_lock(&fk_m);
        if (fk_npipes < sizeof(fk_pipes) / sizeof(fk_pipes[0]))
            fk_pipes[fk_npipes++] = p;
        pthread_mutex_unlock(&fk_m);
    }
    return p;
}

/* the stack ends the transfer of the pipe(s) with this address (late); an IN transfer gets the scripted payload */
void fk_complete_pipe(unsigned char addr, unsigned status, unsigned actual)
{
    unsigned i, n;
    pthread_mutex_lock(&fk_m);
    n = fk_npipes;
    pthread_mutex_unlock(&fk_m);
    for (i = 0; i < n; ++i) {
        struct usbd_urb* u = 0;
        pthread_mutex_lock(&fk_m);
        if (fk_pipes[i]->addr == addr)
            u = fk_pipes[i]->pend;
        pthread_mutex_unlock(&fk_m);
        if (u) {
            if (u->flags & URB_DIR_IN)
                copy_in(u);
            complete(u, status, actual);
        }
    }
}

/* the stack ends every transfer it still holds (late) */
void fk_complete_all(unsigned status, unsigned actual)
{
    unsigned i, n;
    pthread_mutex_lock(&fk_m);
    n = fk_npipes;
    pthread_mutex_unlock(&fk_m);
    for (i = 0; i < n; ++i) {
        struct usbd_urb* u;
        pthread_mutex_lock(&fk_m);
        u = fk_pipes[i]->pend;
        pthread_mutex_unlock(&fk_m);
        if (u) {
            if (u->flags & URB_DIR_IN)
                copy_in(u);
            complete(u, status, actual);
        }
    }
}

unsigned fk_connects(void)
{
    unsigned v;
    pthread_mutex_lock(&fk_m);
    v = n_connect;
    pthread_mutex_unlock(&fk_m);
    return v;
}

unsigned fk_disconnects(void)
{
    unsigned v;
    pthread_mutex_lock(&fk_m);
    v = n_disconnect;
    pthread_mutex_unlock(&fk_m);
    return v;
}

unsigned fk_aborts(void)
{
    unsigned v;
    pthread_mutex_lock(&fk_m);
    v = n_abort;
    pthread_mutex_unlock(&fk_m);
    return v;
}

unsigned fk_pipe_io(struct usbd_pipe* p)
{
    unsigned v;
    pthread_mutex_lock(&fk_m);
    v = p->io;
    pthread_mutex_unlock(&fk_m);
    return v;
}

unsigned fk_pipe_aborts(struct usbd_pipe* p)
{
    unsigned v;
    pthread_mutex_lock(&fk_m);
    v = p->aborts;
    pthread_mutex_unlock(&fk_m);
    return v;
}

/* transfers the stack holds now (submitted with FK_NEVER and not yet ended) */
unsigned fk_pending_now(void)
{
    unsigned n;
    pthread_mutex_lock(&fk_m);
    n = fk_pend_now;
    pthread_mutex_unlock(&fk_m);
    return n;
}

/* transfers the stack held at the last usbd_disconnect */
unsigned fk_pending_at_disconnect(void)
{
    unsigned n;
    pthread_mutex_lock(&fk_m);
    n = fk_pend_at_disc;
    pthread_mutex_unlock(&fk_m);
    return n;
}

/* transfers submitted after the connection they belong to was disconnected */
unsigned fk_io_after_disconnect(void)
{
    unsigned n;
    pthread_mutex_lock(&fk_m);
    n = fk_io_after_disc;
    pthread_mutex_unlock(&fk_m);
    return n;
}

/* usbd_abort_pipe calls made after the disconnect */
unsigned fk_abort_after_disconnect(void)
{
    unsigned n;
    pthread_mutex_lock(&fk_m);
    n = fk_abort_after_disc;
    pthread_mutex_unlock(&fk_m);
    return n;
}

/* asynchronous OUT submissions so far, and the first bytes of the last one (at most FK_OUT_KEEP) */
unsigned fk_out_submits(void)
{
    unsigned n;
    pthread_mutex_lock(&fk_m);
    n = fk_out_n;
    pthread_mutex_unlock(&fk_m);
    return n;
}

unsigned fk_last_out(unsigned char* b, unsigned n)
{
    unsigned k;
    pthread_mutex_lock(&fk_m);
    k = fk_out_last_n < n ? fk_out_last_n : n;
    memcpy(b, fk_out_last, k);
    pthread_mutex_unlock(&fk_m);
    return k;
}

unsigned fk_attach_count(void)
{
    unsigned n;
    pthread_mutex_lock(&fk_m);
    n = fk_natt;
    pthread_mutex_unlock(&fk_m);
    return n;
}

usbd_device_instance_t fk_attach_get(unsigned i)
{
    usbd_device_instance_t v;
    pthread_mutex_lock(&fk_m);
    v = fk_att[i % 32];
    pthread_mutex_unlock(&fk_m);
    return v;
}

/* from now on every call into the fake is counted; the test calls it after nbt_carplay_main has returned */
void fk_mark_after_return(void)
{
    pthread_mutex_lock(&fk_m);
    fk_marked = 1;
    pthread_mutex_unlock(&fk_m);
}

unsigned fk_calls_after_mark(void)
{
    unsigned n;
    pthread_mutex_lock(&fk_m);
    n = fk_after_mark;
    pthread_mutex_unlock(&fk_m);
    return n;
}
