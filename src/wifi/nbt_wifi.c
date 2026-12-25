/* nbt_wifi: the access point for wireless CarPlay on a USB Wi-Fi stick (WUSB_IDS: TP-Link Archer T2U Nano, RTL8821AU;
 * Archer T3U, RTL8812BU) plugged into the NBT (docs/WIRELESS-LOCAL-WIFI.md).
 * SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu
 * (license and the section 7 permission for the head unit's libraries: NOTICE.md, "GPLv3 parts")
 *
 *   wifi_usb.c         the stick (QNX usbdi): registers, bulk pipes, plugged / unplugged
 *   rtwn/rtwn_r21au.c  the RTL8821AU, ported from FreeBSD rtwn: firmware, MAC / BB / RF, channel, beacon queue
 *   rtw88/rtw88_glue.c the RTL8812BU / RTL8822BU: Linux's rtw88, unchanged, driven as mac80211 drives it
 *   wifi_ap.c          the access point: beacons, association, WPA2-PSK (CCMP), power save
 *   wifi_dhcp.c        DHCP for the station: 192.168.105.10..99, the car is 192.168.105.1
 *   wifi_onboard.c     instead of a stick: the NBT's own Wi-Fi module (--onboard)
 *   wifi_link.c        the socket to nbt_carplay (WIFI_LINK_PATH): Ethernet frames both ways, the access point's data
 *
 * Runs for as long as native_service keeps it (local wireless mode): waits for the stick (also plugged in later),
 * brings the access point up, and when the stick goes (unplugged, an error) takes it down and waits again. One
 * nbt_carplay at a time is connected to the socket; it gets the access point's data (WL_LINK_UP) at once and again
 * after every restart of the access point.
 *
 * usage: nbt_wifi [--conf FILE] [--firmware FILE] [--socket PATH] [--probe | --onboard | --onboard-probe]
 *   --probe           lists the sticks the USB stack reports (2 s) and ends
 *   --onboard         the head unit's own Wi-Fi module instead of a stick
 *   --onboard-probe   exit status 0: it has one, 1: none
 * Exit status: 0 stopped (SIGTERM), 1 could not start (wifi.conf, firmware), 2 wrong arguments, 3 switched off
 * (NBT_WIFI=0).
 */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>
#include "mbedtls/sha256.h"
#include "rtw88/rtw88_nbt.h"
#include "rtwn/rtwn_port.h"
#include "vin7.h"
#include "wifi_ap.h"
#include "wifi_conf.h"
#include "wifi_dhcp.h"
#include "wifi_health.h"
#include "wifi_link.h"
#include "wifi_onboard.h"
#include "wifi_usb.h"

const struct wusb_id WUSB_IDS[] = {
    {0x2357, 0x011e, "RTL8821AU", WUSB_RTL8821AU},   /* TP-Link Archer T2U Nano (FreeBSD rtwn: RTL8821AU) */
    {0x2357, 0x012d, "RTL8812BU", WUSB_RTW88},   /* TP-Link Archer T3U (Linux rtw88: rtw8822bu) */
    {0x2357, 0x012e, "RTL8812BU", WUSB_RTW88},   /* TP-Link Archer T3U Nano */
    {0x2c4e, 0x010a, "RTL8812BU", WUSB_RTW88},   /* Mercusys MA30N AC1300 Nano (Linux rtw88: rtw8822bu) */
    {0x2c4e, 0x0102, "RTL8188EUS", WUSB_RTL8188EU},   /* Mercusys MW150US (FreeBSD rtwn: RTL8188EU), 2.4 GHz only */
    {0, 0, 0, 0}};
/* BMW's media launcher (vdev-medialaunch) probes a USB device it does not know 2 to 3 s after it appears, with a USB
 * reset (usbd_reset_device; car 2026-12-16, three plug-ins of the T3U: in rtw88's first second of starting it). An
 * rtw88 stick is left alone till then, so that the reset does not fall into the start that loads its firmware; the
 * RTL8188EU too. */
#define LAUNCHER_MS 5000
/* the channel of a 2.4 GHz-only stick when wifi.conf's is a 5 GHz one */
#define CHANNEL_24 6
/* the firmware of each driver (WUSB_IDS[].driver) */
#define FIRMWARE_DIR "/var/opt/hmi/data/rw/NbtAndroidAutoRT/wifi-firmware/"
static const struct {
    const char* file;
    unsigned size;
    const char* sha256;
} FIRMWARE[WUSB_DRIVERS] = {{"rtl8821aufw.bin", 27804u, "3655d83ca6c56ed934f86402c9e3452e4b329ec970b1b07be8c52281a4f55df3"},
                 {"rtw8822b_fw.bin", 161240u, "a72da690597bfa99d8eb6fc2ab090d18d8ad92ac2befd35db1c9e3662d8d8418"},
                 {"rtl8188eufw.bin", 13904u, "1241ddbfc87f0495e0bf09d8b94c94680b60a3d8eeab89462b3c4d8d3e8a1ee0"}};

static volatile int g_stop;
static pthread_mutex_t g_log = PTHREAD_MUTEX_INITIALIZER;

void say(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void say(const char* fmt, ...)
{
    struct timespec ts;
    va_list ap;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    pthread_mutex_lock(&g_log);
    printf("%5ld.%03ld ", (long)ts.tv_sec % 100000, ts.tv_nsec / 1000000);
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    putchar('\n');
    pthread_mutex_unlock(&g_log);
}

static long long ms_now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static void random_bytes(unsigned char* out, unsigned n)
{
    int fd = open("/dev/urandom", O_RDONLY);
    unsigned got = 0;
    if (fd < 0)
        fd = open("/dev/random", O_RDONLY);
    while (fd >= 0 && got < n) {
        const ssize_t r = read(fd, out + got, n - got);
        if (r <= 0)
            break;
        got += (unsigned)r;
    }
    if (fd >= 0)
        close(fd);
    if (got < n) {   /* not expected on the NBT: the clock as a last resort */
        unsigned long long x = (unsigned long long)ms_now() * 6364136223846793005ULL + (unsigned long long)getpid();
        for (; got < n; ++got) {
            x = x * 6364136223846793005ULL + 1442695040888963407ULL;
            out[got] = (unsigned char)(x >> 56);
        }
    }
}

static const char* mac_text(const unsigned char* m, char* b)
{
    sprintf(b, "%02x:%02x:%02x:%02x:%02x:%02x", m[0], m[1], m[2], m[3], m[4], m[5]);
    return b;
}

/* ---- the chip (rtwn_port.h's hooks) ---- */

static struct rtwn_softc g_sc;
static struct wusb* g_usb;
/* data frames the stick did not take within a second: in a row, in all */
static volatile unsigned g_out_bad, g_out_failed;
static volatile int g_restarting;   /* chip_again() */
#define OUT_BAD_MAX 2u   /* that many in a row: the stick (the RTL8188EU) is started again */
static int g_rtw88;   /* the stick in use is rtw88's */
static const struct rtwn_chip* g_chip = &RTWN_R21AU;   /* else: rtwn's port for its chip */

static void chip_log(const char* who, const char* fmt, va_list a)
{
    char b[256];
    size_t n;
    vsnprintf(b, sizeof(b), fmt, a);
    n = strlen(b);
    while (n && b[n - 1] == '\n')
        b[--n] = 0;
    say("%s: %s", who, b);
}

void rtwn_log(const char* fmt, ...)
{
    va_list a;
    va_start(a, fmt);
    chip_log("rtwn", fmt, a);
    va_end(a);
}

void rtw88_log(const char* fmt, ...)
{
    va_list a;
    va_start(a, fmt);
    chip_log("rtw88", fmt, a);
    va_end(a);
}

int rtwn_usb_write_region_1(struct rtwn_softc* sc, uint16_t addr, uint8_t* buf, int len)
{
    const int rc = wusb_reg((struct wusb*)sc->usb, 0, addr, buf, (unsigned)len);
    if (rc == ENXIO)
        sc->gone = 1;
    return rc;
}

int rtwn_usb_read_region_1(struct rtwn_softc* sc, uint16_t addr, uint8_t* buf, int len)
{
    const int rc = wusb_reg((struct wusb*)sc->usb, 1, addr, buf, (unsigned)len);
    if (rc == ENXIO)
        sc->gone = 1;
    return rc;
}

void rtwn_delay(struct rtwn_softc* sc, int usec)
{
    (void)sc;
    wusb_spin_us((unsigned)usec);
}

/* rtwn_usb_setup_endpoints(): management frames and beacons on the first bulk-out pipe, best-effort data on the third
 * (with three or four), else on the first; the RTL8188EU with two: the second (r92cu_set_qmap() maps best effort to the
 * normal queue) */
int rtwn_r21au_send(struct rtwn_softc* sc, int pipe, const uint8_t* buf, int len)
{
    struct wusb* u = (struct wusb*)sc->usb;
    const unsigned n = wusb_nout(u);
    const unsigned i = pipe != 1 ? 0 : n >= 3 ? 2 : n == 2 && g_chip == &RTWN_R88EU ? 1 : 0;
    const int rc = wusb_out(u, i, buf, (unsigned)len, 1000);
    if (rc == ENXIO)
        sc->gone = 1;
    if (pipe == 1) {
        if (rc) {
            ++g_out_failed;
            ++g_out_bad;
        } else
            g_out_bad = 0;
    }
    return rc;
}

/* ---- the link to nbt_carplay ---- */

static const char* g_socket = WIFI_LINK_PATH;
static pthread_mutex_t g_link_m = PTHREAD_MUTEX_INITIALIZER;
static int g_client = -1;
static struct wl_up g_up;          /* the access point's data while it is up */
static volatile int g_up_valid;
static unsigned char g_sta_mac[6];
static volatile int g_sta_joined;
static unsigned char g_lease[10];
static volatile int g_lease_valid;
static volatile int g_went;        /* nbt_carplay's socket closed: its session, or its try, is over */

/* What goes to nbt_carplay waits here for link_writer(): the thread that reads the stick never waits for nbt_carplay
 * (2026-12-24; its socket holds little, and the stick has to keep what it receives meanwhile, the RTL8188EU in 9 KB) */
#define LINKQ (512u * 1024u)
#define LINKQ_KEEP 8192u   /* of it for the other records when frames have filled it */
static unsigned char g_lq[LINKQ];
static unsigned g_lq_at, g_lq_n, g_lq_most, g_lq_dropped;   /* with g_link_m; the most and the dropped of these 30 s */
static pthread_cond_t g_lq_c = PTHREAD_COND_INITIALIZER;
static pthread_mutex_t g_send_m = PTHREAD_MUTEX_INITIALIZER;   /* a send in link_writer(); taken after g_link_m */

static void link_send(unsigned type, const void* p, unsigned n)
{
    unsigned char b[3 + WL_MAX];
    const unsigned k = wl_put(b, sizeof(b), type, p, n);
    pthread_mutex_lock(&g_link_m);
    if (g_client >= 0 && k) {
        if (g_lq_n + k > LINKQ - (type == WL_FRAME_TO_STACK ? LINKQ_KEEP : 0))
            ++g_lq_dropped;
        else {
            const unsigned at = (g_lq_at + g_lq_n) % LINKQ, i = k < LINKQ - at ? k : LINKQ - at;
            memcpy(g_lq + at, b, i);
            memcpy(g_lq, b + i, k - i);
            g_lq_n += k;
            if (g_lq_n > g_lq_most)
                g_lq_most = g_lq_n;
            pthread_cond_signal(&g_lq_c);
        }
    }
    pthread_mutex_unlock(&g_link_m);
}

/* This thread runs before the head unit's pages and the picture's decoding (10 and 11): what the stick has received or is
 * to send does not wait for them. The sound's thread in nbt_carplay has 18 and 21, the USB stack 21. */
static void before_others(int prio)
{
    struct sched_param p;
    int policy;
    if (!pthread_getschedparam(pthread_self(), &policy, &p)) {
        p.sched_priority = prio;
        pthread_setschedparam(pthread_self(), SCHED_RR, &p);
    }
}

static void* link_writer(void* arg)
{
    static unsigned char b[16384];
    (void)arg;
    before_others(19);
    for (;;) {
        unsigned n, at = 0;
        int c;
        pthread_mutex_lock(&g_link_m);
        while (!g_lq_n || g_client < 0)
            pthread_cond_wait(&g_lq_c, &g_link_m);
        c = g_client;
        n = g_lq_n < LINKQ - g_lq_at ? g_lq_n : LINKQ - g_lq_at;
        if (n > sizeof(b))
            n = sizeof(b);
        memcpy(b, g_lq + g_lq_at, n);
        g_lq_at = (g_lq_at + n) % LINKQ;
        g_lq_n -= n;
        pthread_mutex_lock(&g_send_m);
        pthread_mutex_unlock(&g_link_m);
        while (at < n) {
            const ssize_t r = send(c, b + at, n - at, 0);
            if (r <= 0) {
                if (r < 0 && errno == EINTR)
                    continue;
                shutdown(c, SHUT_RDWR);   /* link_thread() closes it */
                break;
            }
            at += (unsigned)r;
        }
        pthread_mutex_unlock(&g_send_m);
    }
    return 0;
}

/* before the program ends: what waits is still sent */
static void link_flush(void)
{
    int i, n = 1;
    for (i = 0; i < 25 && n; ++i) {
        usleep(20000);
        pthread_mutex_lock(&g_link_m);
        n = g_client >= 0 && g_lq_n;
        pthread_mutex_unlock(&g_link_m);
    }
}

/* the largest buffer the stack gives a socket (it refuses more than its limit altogether) */
static void socket_room(int s, int what)
{
    int n;
    for (n = 262144; n >= 32768 && setsockopt(s, SOL_SOCKET, what, &n, sizeof(n)); n -= 32768) {
    }
}

/* WIFI_AP_FILE for wired nbt_carplay (through .tmp + rename); removed when the access point goes down */
static void ap_file(int up)
{
    char m[18];
    FILE* f;
    if (!up) {
        unlink(WIFI_AP_FILE);
        return;
    }
    {
        char text[300], old[300];
        FILE* k;
        size_t n = 0;
        snprintf(text, sizeof(text), "ssid %s\npassphrase %s\nchannel %u\nbssid %s\n", g_up.ssid, g_up.passphrase,
                 g_up.channel, mac_text(g_up.bssid, m));
        f = fopen(WIFI_AP_FILE ".tmp", "w");
        if (f) {
            fputs(text, f);
            fclose(f);
            chmod(WIFI_AP_FILE ".tmp", 0600);
            rename(WIFI_AP_FILE ".tmp", WIFI_AP_FILE);
        }
        /* kept on flash for a wired session without the stick (one USB port); written only when it changed */
        k = fopen(WIFI_AP_KEPT, "r");
        if (k) {
            n = fread(old, 1, sizeof(old) - 1, k);
            fclose(k);
        }
        old[n] = 0;
        if (strcmp(old, text)) {
            f = fopen(WIFI_AP_KEPT ".tmp", "w");
            if (f) {
                fputs(text, f);
                fclose(f);
                chmod(WIFI_AP_KEPT ".tmp", 0600);
                rename(WIFI_AP_KEPT ".tmp", WIFI_AP_KEPT);
                say("wifi: the network kept in %s (for a wired session's offer without the stick)", WIFI_AP_KEPT);
            }
        }
    }
}

static void link_up_send(void)
{
    unsigned char b[200];
    unsigned k;
    if (!g_up_valid)
        return;
    k = wl_up_put(b, sizeof(b), &g_up);
    if (k)
        link_send(WL_LINK_UP, b + 3, k - 3);
}

/* ---- the access point ---- */

static pthread_mutex_t g_ap_m = PTHREAD_MUTEX_INITIALIZER;
static struct ap g_ap;
static struct dhcp_server g_dhcp;
static volatile int g_beacon_dirty;
static long long g_beacons_off_until;
static int g_onboard;   /* the head unit's own module: no stick, no 802.11 of ours */
static unsigned long long g_write_failed;
static struct ieee80211_channel g_chan;

static int ap_send(void* ctx, const unsigned char* f, unsigned n, int mgmt, int mcast, unsigned rate, int sgi)
{
    unsigned char b[RTWN_TX_DESC_SIZE + 2400];
    (void)ctx;
    if (g_rtw88)
        return rtw88_nbt_tx(f, n);   /* rate and guard interval: the firmware's rate adaptation */
    if ((unsigned)g_sc.txdesc_len + 8 + n > sizeof(b) || g_sc.gone)
        return -1;
    /* till the start again nothing is sent: every frame would hold g_ap_m for another second, and run() needs it */
    if (g_restarting || (g_chip->check && g_out_bad >= OUT_BAD_MAX))
        return -1;
    memcpy(b + g_sc.txdesc_len, f, n);
    n = (unsigned)g_chip->tx_desc(&g_sc, b, (int)n, mgmt, mcast, (uint8_t)rate, sgi);
    return rtwn_r21au_send(&g_sc, mgmt ? 0 : 1, b, (int)n) ? -1 : 0;
}

/* The RTL8188EU's data frames: a thread takes them from the access point's queue (wifi_ap.h, "Data frames through a queue")
 * and gives them to the chip without holding g_ap_m, so a chip that takes none for a while does not stop the receiving. */
static pthread_cond_t g_tx_c = PTHREAD_COND_INITIALIZER;     /* with g_ap_m: there may be something to send */
static pthread_mutex_t g_tx_m = PTHREAD_MUTEX_INITIALIZER;   /* a frame is on its way into the chip; taken after g_ap_m */
static volatile int g_tx_run;

static void ap_wake(void* ctx)
{
    (void)ctx;
    pthread_cond_signal(&g_tx_c);
}

static void* tx_thread(void* arg)
{
    static unsigned char b[RTWN_TX_DESC_SIZE + 8 + 1600];
    const unsigned at = (unsigned)g_sc.txdesc_len;
    (void)arg;
    before_others(19);
    for (;;) {
        unsigned n = 0, rate = 0;
        int sgi = 0, rc;
        pthread_mutex_lock(&g_ap_m);
        while (g_tx_run && (g_restarting || g_out_bad >= OUT_BAD_MAX ||
                            !(n = ap_tx_take(&g_ap, b + at, (unsigned)sizeof(b) - at - 8, &rate, &sgi))))
            pthread_cond_wait(&g_tx_c, &g_ap_m);   /* run() signals every 10 ms while something waits */
        if (n) {
            g_sc.tx_tag = g_ap.tag;
            n = (unsigned)g_chip->tx_desc(&g_sc, b, (int)n, g_ap.ask ? RTWN_TX_REPORT : 0, 0, (uint8_t)rate, sgi);
            pthread_mutex_lock(&g_tx_m);
        }
        pthread_mutex_unlock(&g_ap_m);
        if (!n)
            return 0;
        rc = rtwn_r21au_send(&g_sc, 1, b, (int)n);
        pthread_mutex_unlock(&g_tx_m);
        pthread_mutex_lock(&g_ap_m);
        if (rc)
            ap_tx_back(&g_ap);
        else
            ap_tx_sent(&g_ap);
        pthread_mutex_unlock(&g_ap_m);
        if (g_sc.gone)
            return 0;
        if (rc)
            usleep(5000);   /* not one after another when the USB stack refuses them at once */
    }
}

static void tx_stop(pthread_t* tx, int* tx_on)
{
    if (!*tx_on)
        return;
    pthread_mutex_lock(&g_ap_m);
    g_tx_run = 0;
    pthread_cond_signal(&g_tx_c);
    pthread_mutex_unlock(&g_ap_m);
    pthread_join(*tx, 0);
    *tx_on = 0;
}

static void ap_to_stack(void* ctx, const unsigned char* eth, unsigned n)
{
    unsigned char out[600], leased[4];
    unsigned out_n = 0;
    char log[160];
    (void)ctx;
    if (dhcp_input(&g_dhcp, eth, n, ms_now(), out, sizeof(out), &out_n, log, sizeof(log), leased)) {
        if (log[0])
            say("wifi: %s", log);
        if (out_n && g_onboard)
            onboard_write(out, out_n);
        else if (out_n)
            ap_from_stack(&g_ap, out, out_n);   /* within ap_rx, under g_ap_m */
        if (leased[0]) {
            unsigned char l[10];
            memcpy(l, eth + 6, 6);
            memcpy(l + 6, leased, 4);
            pthread_mutex_lock(&g_link_m);
            memcpy(g_lease, l, 10);
            g_lease_valid = 1;
            pthread_mutex_unlock(&g_link_m);
            link_send(WL_LEASE, l, 10);
        }
        return;
    }
    link_send(WL_FRAME_TO_STACK, eth, n);
}

static void ap_event(void* ctx, int ev, const unsigned char mac[6], unsigned arg)
{
    char m[18];
    unsigned char b[8];
    (void)ctx;
    if (ev == AP_BEACON_CHANGED) {
        g_beacon_dirty = 1;
    } else if (ev == AP_JOINED) {
        say("wifi: station %s joined (AID %u)", mac_text(mac, m), arg);
        if (g_rtw88)
            rtw88_nbt_sta(&g_ap.sta, 1);   /* mac80211's sta_add: rate adaptation, media status */
        else
            g_chip->media_status(&g_sc, 2, 1);   /* rtwn_newassoc(): the firmware's MSR report for its macid */
    } else if (ev == AP_CONNECTED) {
        say("wifi: station %s joined, handshake done", mac_text(mac, m));
        pthread_mutex_lock(&g_link_m);
        memcpy(g_sta_mac, mac, 6);
        g_sta_joined = 1;
        pthread_mutex_unlock(&g_link_m);
        link_send(WL_STA_JOINED, mac, 6);
    } else if (ev == AP_LEFT) {
        say("wifi: station %s left (reason %u)", mac_text(mac, m), arg);
        pthread_mutex_lock(&g_link_m);
        g_sta_joined = 0;
        g_lease_valid = 0;
        pthread_mutex_unlock(&g_link_m);
        if (g_rtw88)
            rtw88_nbt_sta(&g_ap.sta, 0);
        else if (!g_sc.gone)
            g_chip->media_status(&g_sc, 2, 0);   /* rtwn_node_free() */
        memcpy(b, mac, 6);
        b[6] = (unsigned char)(arg >> 8);
        b[7] = (unsigned char)arg;
        link_send(WL_STA_LEFT, b, 8);
    }
}

static void ap_log(void* ctx, const char* text)
{
    (void)ctx;
    say("wifi: %s", text);
}

static void ap_random(void* ctx, unsigned char* out, unsigned n)
{
    (void)ctx;
    random_bytes(out, n);
}

static long long ap_now(void* ctx)
{
    (void)ctx;
    return ms_now();
}

/* the beacon into the chip (again after a TIM change); 0 = ok, -1 = failed */
static int push_beacon(void)
{
    unsigned char b[512];
    unsigned n;
    pthread_mutex_lock(&g_ap_m);
    n = ap_beacon(&g_ap, b, sizeof(b));
    g_beacon_dirty = 0;
    pthread_mutex_unlock(&g_ap_m);
    if (n && (g_rtw88 ? rtw88_nbt_beacon(b, n)
                      : g_chip->beacon(&g_sc, b, (int)n, g_chan.ic_flags & IEEE80211_CHAN_5GHZ ? 1 : 0))) {
        say("wifi: the beacon could not be put into the chip");
        g_beacon_dirty = 1;   /* again in 200 ms (run) */
        return -1;
    }
    return 0;
}

static pthread_mutex_t g_radio_m = PTHREAD_MUTEX_INITIALIZER;   /* the IQ calibration puts the beacon's switch back */

static void beacon_enable(int on)
{
    pthread_mutex_lock(&g_radio_m);
    if (g_rtw88)
        rtw88_nbt_beacon_enable(on);
    else
        g_chip->beacon_enable(&g_sc, on);
    pthread_mutex_unlock(&g_radio_m);
}

/* ---- threads: received frames; nbt_carplay's socket ---- */

static volatile int g_rx_run;
static unsigned long long g_rx_transfers, g_rx_frames, g_rx_c2h;
static volatile long g_rssi_sum;   /* of the phone's frames since the last line in the log */
static volatile unsigned g_rssi_n;
static unsigned g_arrived_at[9];   /* our frames by the rate at which they arrived: MCS 0..7, any other */
static volatile unsigned g_from_at[20];   /* the phone's by theirs (RTWN_RIDX_*: 1-11 Mbit/s, 6-54, MCS 0..7), for the log */
static volatile int g_weakest;     /* the weakest of its frames since gain_tick()'s last look, dBm (0: none) */

static void rx_frame(const unsigned char* f, unsigned n)
{
    ++g_rx_frames;
    pthread_mutex_lock(&g_ap_m);
    ap_rx(&g_ap, f, n);
    pthread_mutex_unlock(&g_ap_m);
}

static void* rx_thread(void* arg)
{
    static unsigned char b[24 * 512];
    (void)arg;
    before_others(20);
    while (g_rx_run && !g_sc.gone && !wusb_gone(g_usb) && !wusb_wedged(g_usb)) {
        const int n = g_rtw88 ? rtw88_nbt_rx(rx_frame) : wusb_in(g_usb, b, sizeof(b), 500);
        int at = 0;
        if (n < 0)
            break;
        if (!n)
            continue;
        ++g_rx_transfers;
        while (!g_rtw88 && at < n) {
            int used = 0, flen = 0, rssi = 0, c2h = 0;
            const uint8_t* f = g_chip->rx_next(&g_sc, b + at, n - at, &used, &flen, &rssi, &c2h);
            if (c2h) {
                ++g_rx_c2h;
                if (g_ap.queued && g_sc.rpt_ok >= 0) {
                    pthread_mutex_lock(&g_ap_m);
                    ap_tx_done(&g_ap, g_sc.rpt_tag, g_sc.rpt_ok, (unsigned)g_sc.rpt_tries);
                    if (g_sc.rpt_ok)
                        ++g_arrived_at[g_sc.rpt_rate >= 12 && g_sc.rpt_rate < 20 ? g_sc.rpt_rate - 12 : 8];
                    pthread_mutex_unlock(&g_ap_m);
                }
            }
            if (f && flen >= 16 && g_ap.sta.state && !memcmp(f + 10, g_ap.sta.mac, 6)) {
                if (rssi) {
                    g_rssi_sum += rssi;
                    ++g_rssi_n;
                }
                if (g_chip->gain) {
                    if (g_sc.rx_dbm && g_sc.rx_dbm < g_weakest)
                        g_weakest = g_sc.rx_dbm;
                    if (g_sc.rx_rate >= 0 && g_sc.rx_rate < 20)
                        ++g_from_at[g_sc.rx_rate];
                }
            }
            if (f)
                rx_frame(f, (unsigned)flen);
            if (used <= 0)
                break;
            at += used;
        }
    }
    return 0;
}

static void* link_thread(void* arg)
{
    int ls;
    struct sockaddr_un a;
    (void)arg;
    unlink(g_socket);   /* a stale one from an earlier run */
    ls = socket(AF_UNIX, SOCK_STREAM, 0);
    memset(&a, 0, sizeof(a));
    a.sun_family = AF_UNIX;
    snprintf(a.sun_path, sizeof(a.sun_path), "%s", g_socket);
    if (ls < 0 || bind(ls, (struct sockaddr*)&a, sizeof(a)) < 0 || listen(ls, 2) < 0) {
        say("link: %s could not be made: %s", g_socket, strerror(errno));
        return 0;
    }
    chmod(g_socket, 0600);
    say("link: waiting for nbt_carplay on %s", g_socket);
    before_others(19);
    while (!g_stop) {
        static struct wl_reader r;
        unsigned char buf[4096];
        int c = accept(ls, 0, 0), hello = 0;
        if (c < 0) {
            if (errno != EINTR)
                usleep(200000);
            continue;
        }
        {   /* the hello first */
            unsigned char h[64];
            const unsigned k = wl_put(h, sizeof(h), WL_HELLO, WIFI_LINK_HELLO, (unsigned)strlen(WIFI_LINK_HELLO));
            if (send(c, h, k, 0) != (ssize_t)k) {
                close(c);
                continue;
            }
        }
        socket_room(c, SO_SNDBUF);
        socket_room(c, SO_RCVBUF);
        pthread_mutex_lock(&g_link_m);
        g_client = c;
        g_lq_n = 0;
        pthread_mutex_unlock(&g_link_m);
        say("link: nbt_carplay connected");
        link_up_send();
        {
            unsigned char mac[6], lease[10];
            int joined, leased;
            pthread_mutex_lock(&g_link_m);
            joined = g_sta_joined;
            if (joined)
                memcpy(mac, g_sta_mac, 6);
            leased = g_lease_valid;
            if (leased)
                memcpy(lease, g_lease, 10);
            pthread_mutex_unlock(&g_link_m);
            if (joined)
                link_send(WL_STA_JOINED, mac, 6);
            if (leased)
                link_send(WL_LEASE, lease, 10);
        }
        wl_init(&r);
        for (;;) {
            const ssize_t n = recv(c, buf, sizeof(buf), 0);
            unsigned at = 0, type, len;
            const unsigned char* p;
            int got;
            if (n <= 0)
                break;
            while (at < (unsigned)n) {
                at += wl_feed(&r, buf + at, (unsigned)n - at);
                while ((got = wl_next(&r, &type, &p, &len)) == 1) {
                    if (!hello) {
                        if (type != WL_HELLO || len != strlen(WIFI_LINK_HELLO) || memcmp(p, WIFI_LINK_HELLO, len)) {
                            say("link: not nbt_carplay's hello: dropped");
                            got = -1;
                            break;
                        }
                        hello = 1;
                    } else if (g_onboard) {
                        if (type == WL_FRAME_TO_AIR && g_up_valid && onboard_write(p, len))
                            ++g_write_failed;
                    } else if (type == WL_FRAME_TO_AIR && g_up_valid) {
                        pthread_mutex_lock(&g_ap_m);
                        ap_from_stack(&g_ap, p, len);
                        pthread_mutex_unlock(&g_ap_m);
                    } else if (type == WL_BEACONS && len == 2) {
                        const unsigned s = (unsigned)p[0] << 8 | p[1];
                        g_beacons_off_until = s ? ms_now() + s * 1000LL : 0;
                        say("link: beacons %s", s ? "off for a while" : "on");
                        if (g_up_valid)
                            beacon_enable(!s);
                    }
                }
                if (got < 0)
                    break;
            }
            if (got < 0)
                break;
        }
        pthread_mutex_lock(&g_link_m);
        g_client = -1;
        g_lq_n = 0;
        pthread_mutex_unlock(&g_link_m);
        shutdown(c, SHUT_RDWR);   /* a send in link_writer() ends */
        pthread_mutex_lock(&g_send_m);
        close(c);
        pthread_mutex_unlock(&g_send_m);
        say("link: nbt_carplay went");
        g_went = 1;
    }
    close(ls);
    unlink(g_socket);
    return 0;
}

/* ---- the firmware, the passphrase ---- */

/* the firmware for the chip (FIRMWARE[]): the file at path, else in FIRMWARE_DIR */
static unsigned char* load_firmware(const char* path, int chip, unsigned* size)
{
    unsigned char hash[32];
    char hex[65], name[160];
    unsigned char* b;
    FILE* f;
    long n;
    unsigned i;
    if (!path) {
        snprintf(name, sizeof(name), "%s%s", FIRMWARE_DIR, FIRMWARE[chip].file);
        path = name;
    }
    f = fopen(path, "rb");
    if (!f) {
        say("wifi: firmware %s missing (installed from local/wifi/ with the package)", path);
        return 0;
    }
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    b = n > 0 ? (unsigned char*)malloc((size_t)n) : 0;
    if (!b || fread(b, 1, (size_t)n, f) != (size_t)n) {
        fclose(f);
        free(b);
        say("wifi: firmware %s could not be read", path);
        return 0;
    }
    fclose(f);
    mbedtls_sha256(b, (size_t)n, hash, 0);
    for (i = 0; i < 32; ++i)
        sprintf(hex + 2 * i, "%02x", hash[i]);
    if ((unsigned)n != FIRMWARE[chip].size || strcmp(hex, FIRMWARE[chip].sha256)) {
        say("wifi: firmware %s: %ld bytes, SHA-256 %s; expected %u bytes, %s", path, n, hex, FIRMWARE[chip].size,
            FIRMWARE[chip].sha256);
        free(b);
        return 0;
    }
    say("wifi: firmware %s (%ld bytes, SHA-256 ok)", path, n);
    *size = (unsigned)n;
    return b;
}

static int make_passphrase(char* out, unsigned size)
{
    static const char set[] = "abcdefghijkmnpqrstuvwxyz23456789";
    unsigned char r[16];
    char tmp[300];
    FILE* f;
    unsigned i;
    if (size < 17)
        return -1;
    random_bytes(r, 16);
    for (i = 0; i < 16; ++i)
        out[i] = set[r[i] % (sizeof(set) - 1)];
    out[16] = 0;
    snprintf(tmp, sizeof(tmp), "%s.tmp", WIFI_PSK_FILE);
    f = fopen(tmp, "w");
    if (!f || fprintf(f, "%s\n", out) < 0 || fclose(f)) {
        say("wifi: %s could not be written: the passphrase lasts only this run", WIFI_PSK_FILE);
        return 0;
    }
    chmod(tmp, 0600);
    rename(tmp, WIFI_PSK_FILE);
    say("wifi: a passphrase was made (kept in %s; the iPhone gets it over Bluetooth)", WIFI_PSK_FILE);
    return 0;
}

/* the last 7 characters of the VIN: from the plugin (VIN7_FILE; at a start of the car it may come a little later than we
 * do), else the ones kept from an earlier start; "" when neither is there after 20 s */
static void vin7_get(char out[8])
{
    char kept[8] = "";
    const long long until = ms_now() + 20000;
    const int have = vin7_read(VIN7_KEPT, kept);
    out[0] = 0;
    if (!have && access(VIN7_FILE, F_OK))
        say("wifi: waiting for the car's VIN (the network's name)");
    while (!vin7_read(VIN7_FILE, out) && !have && !g_stop && ms_now() < until)
        usleep(250000);
    if (!out[0]) {
        memcpy(out, kept, 8);
        return;
    }
    if (strcmp(out, kept)) {
        FILE* f = fopen(VIN7_KEPT ".tmp", "w");
        if (f) {
            fprintf(f, "%s\n", out);
            if (!fclose(f)) {
                chmod(VIN7_KEPT ".tmp", 0600);
                rename(VIN7_KEPT ".tmp", VIN7_KEPT);
            }
        }
    }
}

/* ---- one access point run: the stick from plugged in to gone ---- */

static unsigned g_heard[16];   /* the stick's counters at the last lines: 16 bits, from 0 when it is started */

/* ---- the gain its receiver begins with (a chip with chip->gain: the RTL8188EU) ----
 * The reception of a frame begins with this gain, and in the frame's first microseconds the chip lowers it as far as the
 * frame needs. FreeBSD leaves it at 0x20, which fits a frame of -78 dBm: made for an access point far away. The phone is half
 * a metre from the stick, -25 to -45 dBm, and at 0x20 everything else on 2.4 GHz is heard as well: 450 times a second the
 * stick took something for a frame and could not read it (car, 2026-12-25). As long as it tries, it hears nothing else, and
 * does not send. The phone sent a quarter of its frames as 802.11n, at MCS 0 to 1, the others at the old slow rates.
 * As Realtek's own driver: the gain goes with the weakest of the phone's frames, and somewhat further while much is taken for
 * frames that is none; never so far that the phone's weakest frame of the last 3 s would need more. When the phone is not
 * heard, it goes back at once to where the weakest frames are. */
enum { GAIN_MS = 500, GAIN_MOST = 0x38, GAIN_BELOW = 16, GAIN_MORE = 10, GAIN_NOISE_MS = 2000 };
static struct {
    int now;                    /* what the chip has */
    int more;                   /* of GAIN_BELOW taken back, for what is no frame, dB */
    int weak[6];                /* the phone's weakest frame in each of the last half seconds, dBm (0: none) */
    unsigned at;
    long long next, next_noise;
    unsigned was[3];            /* the chip's counters at the last look */
    int low, high, weakest;     /* since the last lines in the log */
    unsigned noise, looks;
} g_gain;

static void gain_new(void)   /* the chip was started: */
{
    g_gain.now = RTWN_GAIN_START;
    memset(g_gain.was, 0, sizeof(g_gain.was));
    memset(g_heard, 0, sizeof(g_heard));
}

static void gain_tick(long long t)
{
    static const int what[3] = {RTWN_HEARD_OFDM_BAD, RTWN_HEARD_OFDM_NONE, RTWN_HEARD_CCK_NONE};
    int weakest = 0, gain = RTWN_GAIN_START, there;
    unsigned i;
    if (t < g_gain.next)
        return;
    g_gain.next = t + GAIN_MS;
    g_gain.weak[g_gain.at++ % 6] = g_weakest;
    g_weakest = 0;
    for (i = 0; i < 6; ++i)
        if (g_gain.weak[i] < weakest)
            weakest = g_gain.weak[i];
    pthread_mutex_lock(&g_ap_m);
    there = g_ap.sta.state == 3 && t - g_ap.sta.last_rx_ms <= (g_ap.sta.dozing ? 1500 : 700);
    pthread_mutex_unlock(&g_ap_m);
    if (t >= g_gain.next_noise) {
        unsigned n = 0;
        g_gain.next_noise = t + GAIN_NOISE_MS;
        for (i = 0; i < 3; ++i) {
            const unsigned h = g_chip->heard(&g_sc, what[i]);
            n += (h - g_gain.was[i]) & 0xffff;
            g_gain.was[i] = h;
        }
        g_gain.noise += n;
        ++g_gain.looks;
        g_gain.more += n > 750 ? 2 : n > 500 ? 1 : n < 250 ? -1 : 0;   /* Realtek's limits, for 2 s */
        if (g_gain.more < 0)
            g_gain.more = 0;
        if (g_gain.more > GAIN_MORE)
            g_gain.more = GAIN_MORE;
    }
    if (there && weakest) {
        gain = weakest - RTWN_GAIN_DBM(0) - GAIN_BELOW + g_gain.more;
        if (gain > GAIN_MOST)
            gain = GAIN_MOST;
        if (gain < RTWN_GAIN_START)
            gain = RTWN_GAIN_START;
        if (weakest < g_gain.weakest)
            g_gain.weakest = weakest;
    }
    if (gain < g_gain.now || gain > g_gain.now + 1) {   /* down at once, up not for a single dB */
        g_chip->gain(&g_sc, gain);
        g_gain.now = gain;
    }
    if (!g_gain.low || g_gain.now < g_gain.low)
        g_gain.low = g_gain.now;
    if (g_gain.now > g_gain.high)
        g_gain.high = g_gain.now;
}

/* The RTL8188EU switched off and on again: what pulling the stick out and plugging it in does, by itself (car 2026-12-24: the
 * connection had died and only that helped). The access point's own state stays (the phone, its keys, its address), so a phone
 * that is still there goes on after a second or two, and nbt_carplay notices nothing. rx: the receiving thread, which is a new
 * one afterwards; 0 = none runs. 0, -1 = the chip did not start in three tries. */
static int chip_again(pthread_t* rx, int* rx_on)
{
    const long long t0 = ms_now();
    int rc = -1, tries;
    g_restarting = 1;
    if (*rx_on) {
        g_rx_run = 0;
        pthread_join(*rx, 0);
        *rx_on = 0;
    }
    pthread_mutex_lock(&g_ap_m);   /* nobody sends meanwhile */
    pthread_mutex_lock(&g_tx_m);
    for (tries = 0; tries < 3 && rc && !g_sc.gone && !g_stop; ++tries) {
        if (tries)
            usleep(500000);
        g_chip->stop(&g_sc);
        rc = g_chip->init(&g_sc, &g_chan);
        if (!rc)
            rc = g_chip->run_ap(&g_sc, g_ap.cfg.bssid, (uint16_t)g_ap.cfg.beacon_tu);
    }
    if (!rc && g_ap.sta.state >= 2)
        g_chip->media_status(&g_sc, 2, 1);
    gain_new();
    ap_tx_restart(&g_ap);
    g_out_bad = 0;
    g_restarting = 0;
    pthread_mutex_unlock(&g_tx_m);
    pthread_mutex_unlock(&g_ap_m);
    if (!rc)
        rc = push_beacon();
    if (!rc && g_beacons_off_until)
        beacon_enable(0);
    if (rc) {
        say("wifi: the stick did not start again (%d)", rc);
        return -1;
    }
    g_chip->check(&g_sc, 1);
    g_rx_run = 1;
    if (pthread_create(rx, 0, rx_thread, 0)) {
        g_rx_run = 0;
        return -1;
    }
    *rx_on = 1;
    say("wifi: the stick started again in %lld ms", ms_now() - t0);
    return 0;
}

/* ---- the RTL8188EU's lines in the log, every 30 s ---- */

/* what the access point has counted since the phone joined */
struct counts {
    unsigned long long in, retried, missed, out, tries, done, unknown, again, old, dozes, awake;
    long long doze_ms;
};

static struct counts counts_now(void)
{
    const struct ap_sta* s = &g_ap.sta;
    struct counts c;
    c.in = s->rx_frames;
    c.retried = s->rx_retried;
    c.missed = s->rx_missed;
    c.out = s->tx_frames;
    c.tries = s->tx_tries;
    c.done = s->tx_done;
    c.unknown = s->tx_unknown;
    c.again = s->tx_again;
    c.old = s->tx_old;
    c.dozes = s->dozes;
    c.awake = s->tx_awake;
    c.doze_ms = s->doze_ms;
    return c;
}

static void stick_say(void)
{
    static struct counts was;   /* at the last lines */
    static unsigned was_failed;
    struct counts c;
    long long wait, doze, gap;
    unsigned at[9], i, n, k;
    const unsigned rn = g_rssi_n, failed = g_out_failed;
    const long rs = g_rssi_sum;
    unsigned long long done;
    char b[200];
    pthread_mutex_lock(&g_ap_m);
    c = counts_now();
    wait = g_ap.sta.tx_wait;
    doze = g_ap.sta.doze_max;
    gap = g_ap.sta.rx_gap;
    g_ap.sta.tx_wait = g_ap.sta.doze_max = g_ap.sta.rx_gap = 0;
    memcpy(at, g_arrived_at, sizeof(at));
    memset(g_arrived_at, 0, sizeof(g_arrived_at));
    pthread_mutex_unlock(&g_ap_m);
    if (c.in < was.in || c.out < was.out || c.dozes < was.dozes)   /* it joined again: from 0 */
        memset(&was, 0, sizeof(was));
    if (failed < was_failed)
        was_failed = 0;
    done = c.done > was.done ? c.done - was.done : 1;
    say("wifi: these 30 s: %llu frames in (%llu of them not at the first try), %llu never came", c.in - was.in,
        c.retried - was.retried, c.missed - was.missed);
    say("wifi: %llu frames out, %llu.%llu tries each, %llu sent again, %llu given up, %llu without a report, %lld ms at most "
        "till one arrived, %u not taken by the stick; arrived at MCS 0-7: %u %u %u %u %u %u %u %u, else %u", c.out - was.out,
        (c.tries - was.tries) / done, (c.tries - was.tries) * 10 / done % 10, c.again - was.again, c.old - was.old,
        c.unknown - was.unknown, wait, failed - was_failed, at[0], at[1], at[2], at[3], at[4], at[5], at[6], at[7], at[8]);
    n = g_sc.phy.n;
    k = n ? n : 1;
    say("wifi: the phone: %ld dBm, MCS %d.%d, EVM %d dB, SNR %d dB, %d kHz off (of %u frames); dozed %llu times, %lld ms in "
        "all, %lld ms at most, %llu frames arrived all the same; silent for %lld ms at most", rn ? rs / (long)rn : 0L,
        g_sc.phy.mcs / (int)k, g_sc.phy.mcs * 10 / (int)k % 10, g_sc.phy.evm / (int)k / 2, g_sc.phy.snr / (int)k / 2,
        g_sc.phy.cfo * 5 / (int)k / 2, n, c.dozes - was.dozes, c.doze_ms - was.doze_ms, doze, c.awake - was.awake, gap);
    g_rssi_n = 0;
    g_rssi_sum = 0;
    memset(&g_sc.phy, 0, sizeof(g_sc.phy));
    if (g_chip->gain) {
        unsigned slow, old = 0;
        slow = g_from_at[0] + g_from_at[1] + g_from_at[2] + g_from_at[3];
        for (i = 4; i < 12; ++i)
            old += g_from_at[i];
        say("wifi: its frames: %u at 1-11 Mbit/s, %u at 6-54, at MCS 0-7: %u %u %u %u %u %u %u %u; the stick's gain %d to %d, now "
            "%d (for %d dBm), the phone's weakest frame %d dBm; no frame, but taken for one: %u a second", slow, old,
            g_from_at[12], g_from_at[13], g_from_at[14], g_from_at[15], g_from_at[16], g_from_at[17], g_from_at[18],
            g_from_at[19], g_gain.low, g_gain.high, g_gain.now, RTWN_GAIN_DBM(g_gain.now), g_gain.weakest,
            g_gain.looks ? g_gain.noise / g_gain.looks * 1000 / GAIN_NOISE_MS : 0);
        for (i = 0; i < 20; ++i)
            g_from_at[i] = 0;
        g_gain.low = g_gain.high = g_gain.now;
        g_gain.weakest = 0;
        g_gain.noise = g_gain.looks = 0;
    }
    if (g_chip->heard) {
        for (i = n = 0; i < 16; ++i) {
            const unsigned h = g_chip->heard(&g_sc, (int)i);
            n += (unsigned)snprintf(b + n, sizeof(b) - n, " %u", (h - g_heard[i]) & 0xffff);
            g_heard[i] = h;
        }
        say("wifi: the stick's own counters 0-15 (%d: no room for it):%s", RTWN_HEARD_FULL, b);
    }
    was = c;
    was_failed = failed;
}

static void stopped(int s)
{
    (void)s;
    g_stop = 1;
}

static int chip_temp(int idle)
{
    int r;
    pthread_mutex_lock(&g_radio_m);
    r = g_chip->temp(&g_sc, idle);
    pthread_mutex_unlock(&g_radio_m);
    return r;
}

/* temp()'s result: the temperature (or the last one), and what was calibrated goes to the log */
static int calibrated(int r, int temp, long long since, unsigned* n_lc, unsigned* n_iq)
{
    if (r & RTWN_TEMP_VALUE)
        temp = r & RTWN_TEMP_VALUE;
    if (r & (RTWN_TEMP_LC | RTWN_TEMP_IQ)) {
        *n_lc += (r & RTWN_TEMP_LC) != 0;
        *n_iq += (r & RTWN_TEMP_IQ) != 0;
        say("wifi: the stick's temperature is %d now: calibrated again (%s%s, %lld ms)", temp, r & RTWN_TEMP_LC ? "LC" : "",
            r & RTWN_TEMP_IQ ? r & RTWN_TEMP_LC ? " and IQ" : "IQ" : "", ms_now() - since);
    }
    return temp;
}

static int run(const struct wifi_conf* set, const unsigned char* fw, unsigned fw_size, const struct wusb_id* id,
               int* need_exit)
{
    struct wifi_conf conf_used = *set;
    const struct wifi_conf* conf = &conf_used;
    struct ap_cfg cfg;
    struct ap_io io;
    struct wifi_health health;
    pthread_t rx, tx;
    char m[18];
    unsigned char mac[6];
    int rc, left = 0, rx_on = 0, tx_on = 0;
    long long next_stats = ms_now() + 30000, next_tick = 0, next_beacon = 0;
    /* the RTL8188EU's look after itself (chip->temp, chip->check): */
    long long next_chip = 0;
    struct wifi_again again;
    const char* why = 0;          /* start it again: the reason */
    int dead = 0;                 /* ... and nothing works till then */
    int watch = 1;                /* chip->check() is asked */
    int phone_seen = 0;           /* a phone was there since its last start */
    int temp = 0;
    unsigned n_lc = 0, n_iq = 0, n_back = 0;
    long long calib_due = 0;      /* since then a calibration waits for a good moment */
    long long next_stands = 0;    /* whether it sends is not looked at before */
    memset(&g_sc, 0, sizeof(g_sc));
    memset(&health, 0, sizeof(health));
    memset(&again, 0, sizeof(again));
    *need_exit = 0;
    g_out_bad = g_out_failed = 0;
    g_went = 0;
    g_rssi_sum = 0;
    g_rssi_n = 0;
    g_beacon_dirty = 0;
    g_beacons_off_until = 0;
    g_rx_transfers = g_rx_frames = g_rx_c2h = 0;
    g_rtw88 = id->driver == WUSB_RTW88;
    g_chip = id->driver == WUSB_RTL8188EU ? &RTWN_R88EU : &RTWN_R21AU;
    if (id->driver == WUSB_RTL8188EU && conf_used.channel > 14) {
        say("wifi: %s has 2.4 GHz only: channel %u instead of %u", id->name, CHANNEL_24, conf_used.channel);
        conf_used.channel = CHANNEL_24;
    }
    g_usb = wusb_open();
    if (!g_usb)
        return -1;
    memset(&g_chan, 0, sizeof(g_chan));
    g_chan.ic_ieee = (uint8_t)conf->channel;
    g_chan.ic_flags = conf->channel > 14 ? IEEE80211_CHAN_5GHZ : IEEE80211_CHAN_2GHZ;
    g_chan.ic_freq = (uint16_t)(conf->channel > 14 ? 5000 + 5 * conf->channel : 2407 + 5 * conf->channel);
    if (g_rtw88) {
        rc = rtw88_nbt_start(g_usb, fw, fw_size, conf->channel, conf->country, mac);
        if (rc) {
            say("wifi: the chip's start failed (%d)", rc);
            goto out;
        }
    } else {
        g_sc.usb = g_usb;
        g_sc.fw_data = fw;
        g_sc.fw_size = fw_size;
        g_sc.ntx = (int)wusb_nout(g_usb);
        rc = g_chip->attach(&g_sc);
        if (rc) {
            say("wifi: the chip did not answer (%d)", rc);
            goto out;
        }
        memcpy(mac, g_sc.sc_ic.ic_macaddr, 6);
        rc = g_chip->init(&g_sc, &g_chan);
        if (rc) {
            say("wifi: the chip's start failed (%d)", rc);
            goto out;
        }
        say("wifi: firmware V%u downloaded and ready", (unsigned)g_sc.fwver);
    }
    say("wifi %04x:%04x %s, MAC %s, %u bulk-out pipes", id->vendor, id->product, id->name, mac_text(mac, m),
        wusb_nout(g_usb));
    say("wifi: radio on, channel %u (%u MHz) set; receiving", conf->channel, (unsigned)g_chan.ic_freq);
    memset(&cfg, 0, sizeof(cfg));
    snprintf(cfg.ssid, sizeof(cfg.ssid), "%s", conf->ssid);
    snprintf(cfg.passphrase, sizeof(cfg.passphrase), "%s", conf->passphrase);
    snprintf(cfg.country, sizeof(cfg.country), "%s", conf->country);
    cfg.channel = conf->channel;
    memcpy(cfg.bssid, mac, 6);
    cfg.beacon_tu = 100;
    if (g_rtw88) {
        cfg.ht_2ss = 1;
        if (conf->channel == 36)
            cfg.ht_40 = 1;
    }
    memset(&io, 0, sizeof(io));
    io.send = ap_send;
    io.to_stack = ap_to_stack;
    io.event = ap_event;
    io.log = ap_log;
    io.random = ap_random;
    io.now_ms = ap_now;
    io.wake = ap_wake;
    pthread_mutex_lock(&g_ap_m);
    rc = ap_init(&g_ap, &cfg, &io);
    g_ap.queued = !g_rtw88 && g_chip == &RTWN_R88EU;
    pthread_mutex_unlock(&g_ap_m);
    if (rc) {
        say("wifi: the WPA2 key could not be made");
        goto out;
    }
    dhcp_init(&g_dhcp, cfg.bssid, (const unsigned char*)"\xc0\xa8\x69\x01", (const unsigned char*)"\xff\xff\xff\x00",
              10, 99, 3600);
    rc = g_rtw88 ? 0 : g_chip->run_ap(&g_sc, cfg.bssid, 100);   /* rtw88's: with the first beacon */
    if (rc) {
        say("wifi: access point mode could not be set (%d)", rc);
        goto out;
    }
    if (push_beacon()) {
        say("wifi: initial beacon failed: resetting");
        health.beacon_wedged = 1;
        rc = -1;
        goto out;
    }
    if (!g_rtw88 && g_chip->check)
        g_chip->check(&g_sc, 1);
    memset(&g_gain, 0, sizeof(g_gain));
    gain_new();
    g_rx_run = 1;
    if (pthread_create(&rx, 0, rx_thread, 0)) {
        g_rx_run = 0;
        rc = -1;
        goto out;
    }
    rx_on = 1;
    if (g_ap.queued) {
        g_tx_run = 1;
        if (pthread_create(&tx, 0, tx_thread, 0)) {
            g_tx_run = 0;
            rc = -1;
            goto out;
        }
        tx_on = 1;
    }
    say("wifi: access point \"%s\" up on channel %u, BSSID %s, WPA2-PSK (CCMP)", cfg.ssid, cfg.channel,
        mac_text(cfg.bssid, m));
    memset(&g_up, 0, sizeof(g_up));
    g_up.channel = cfg.channel;
    memcpy(g_up.bssid, cfg.bssid, 6);
    g_up.security = 2;
    snprintf(g_up.ssid, sizeof(g_up.ssid), "%s", cfg.ssid);
    snprintf(g_up.passphrase, sizeof(g_up.passphrase), "%s", cfg.passphrase);
    memcpy(g_up.ip, "\xc0\xa8\x69\x01", 4);
    memcpy(g_up.netmask, "\xff\xff\xff\x00", 4);
    g_up_valid = 1;
    ap_file(1);
    link_up_send();
    while (!g_stop && !g_sc.gone && !wusb_gone(g_usb) && !wusb_wedged(g_usb)) {
        const long long t = ms_now();
        if (t >= next_tick) {
            next_tick = t + 100;
            pthread_mutex_lock(&g_ap_m);
            ap_tick(&g_ap);
            pthread_mutex_unlock(&g_ap_m);
        }
        if (g_ap.queued) {
            pthread_mutex_lock(&g_ap_m);
            ap_tim(&g_ap);
            pthread_mutex_unlock(&g_ap_m);
        }
        if (g_beacon_dirty && t >= next_beacon) {
            if (wifi_health_beacon(&health, push_beacon() == 0)) {
                say("wifi: beacon push failed %u times in a row: resetting", health.beacon_fails);
                if (g_rtw88 || !g_chip->check)
                    break;
                health.beacon_wedged = 0;
                health.beacon_fails = 0;
                why = "it takes no beacon";
                dead = 1;
            }
            next_beacon = health.beacon_fails ? t + 200 : 0;
        }
        if (!g_rtw88 && g_chip->check) {
            const int state = g_ap.sta.state;
            if (state)
                phone_seen = 1;
            if (g_chip->gain)
                gain_tick(t);
            /* with a phone the calibration (0.1 or 0.3 s without the radio) waits for the moment the phone dozes off: its
             * next music comes after up to 0.4 s. Not for ever: while the picture moves it does not doze */
            if (state && calib_due &&
                ((g_ap.sta.dozing && t - g_ap.sta.doze_since <= 40) || t - calib_due >= 20000)) {
                calib_due = 0;
                temp = calibrated(chip_temp(2), temp, t, &n_lc, &n_iq);
                next_chip = ms_now() + 2000;
            }
            if (t >= next_chip) {
                int r;
                next_chip = t + 2000;
                r = chip_temp(!state);
                if (!(r & RTWN_TEMP_DUE))
                    calib_due = r & RTWN_TEMP_VALUE ? 0 : calib_due;
                else if (!calib_due)
                    calib_due = t;
                temp = calibrated(r, temp, t, &n_lc, &n_iq);
                r = watch ? g_chip->check(&g_sc, 0) : 0;
                if (r < 0)
                    why = "it lost its settings";
                else if (r > 0) {
                    n_back += (unsigned)r;
                    say("wifi: %d of the stick's settings had changed: put back", r);
                }
            }
            if (g_out_bad >= OUT_BAD_MAX) {
                why = "it takes no frames any more";
                dead = 1;
            }
            if (g_ap.queued && t >= next_stands && !why) {
                pthread_mutex_lock(&g_ap_m);
                if (ap_tx_stands(&g_ap))
                    why = "it does not send what it has";
                pthread_mutex_unlock(&g_ap_m);
            }
            if (g_went) {   /* a session or a try is over; the phone silent: the connection had died, or the phone is away */
                long long heard;
                g_went = 0;
                pthread_mutex_lock(&g_ap_m);
                heard = g_ap.sta.state ? g_ap.sta.last_rx_ms : 0;
                pthread_mutex_unlock(&g_ap_m);
                if (phone_seen && !why && (!heard || t - heard > 5000))
                    why = "the session is over and the phone is not heard any more";
            }
            if (why) {
                if (wifi_again_now(&again, t)) {
                    say("wifi: starting the stick again: %s", why);
                    if (chip_again(&rx, &rx_on)) {
                        if (!g_sc.gone && !g_stop)
                            health.beacon_wedged = 1;   /* the process ends: the USB stack starts fresh */
                        break;
                    }
                    phone_seen = 0;
                    calib_due = 0;
                    next_chip = ms_now() + 2000;
                } else if (again.give_up) {
                    say("wifi: %s, and starting it again did not help three times", why);
                    if (dead) {
                        health.beacon_wedged = 1;
                        break;
                    }
                    /* it works all the same: the look at its settings, or at its reports, must be wrong */
                    if (t >= next_stands && g_ap.queued && !strncmp(why, "it does not send", 16))
                        next_stands = t + 60000;
                    else
                        watch = 0;
                    again.give_up = 0;
                }
                why = 0;
                dead = 0;
            }
        }
        if (g_beacons_off_until && t >= g_beacons_off_until) {
            g_beacons_off_until = 0;
            beacon_enable(1);
            say("wifi: beacons on again");
        }
        if (t >= next_stats) {
            char air[80] = "";
            unsigned most, dropped;
            next_stats = t + 30000;
            pthread_mutex_lock(&g_link_m);
            most = g_lq_most;
            dropped = g_lq_dropped;
            g_lq_most = g_lq_dropped = 0;
            pthread_mutex_unlock(&g_link_m);
            if (g_rtw88) {
                int dbm;
                unsigned rate, failed;
                rtw88_nbt_stats(&dbm, &rate, &failed);
                snprintf(air, sizeof(air), "; heard at %d dBm, sent at %u Mbit/s, %u USB transfers failed", dbm, rate / 10,
                         failed);
            }
            /* the station's own frames and everything heard (a busy channel: others' beacons and data) */
            say("wifi: %llu transfers in, %llu frames (%llu management, %llu data, %llu other), %llu reports; station %s, "
                "%llu frames in (%llu never came), %llu out (%llu dropped while it dozed)%s; to nbt_carplay in these 30 s: "
                "%u KB waited at most, %u dropped", g_rx_transfers, g_rx_frames,
                g_ap.rx_mgmt, g_ap.rx_data, g_ap.rx_other, g_rx_c2h, g_ap.sta.state == 3 ? "connected" : g_ap.sta.state ? "joining" : "none",
                g_ap.sta.rx_frames, g_ap.sta.rx_missed, g_ap.sta.tx_frames, g_ap.sta.ps_dropped, air, (most + 1023) / 1024,
                dropped);
            if (!g_rtw88 && g_chip->check) {
                if (g_ap.sta.state || g_rssi_n)
                    stick_say();
                say("wifi: the stick: temperature %d (calibrated at %u / %u), calibrated again %u / %u times, started again %u "
                    "times, %u settings put back", temp, (unsigned)g_sc.temp_lc, (unsigned)g_sc.temp_iq, n_lc, n_iq, again.n,
                    n_back);
            }
        }
        usleep(g_ap.queued ? 10000 : 20000);   /* the queue: a sleeping phone's TIM */
    }
    health.unplugged = g_sc.gone || wusb_gone(g_usb);
    health.usb_wedged = wusb_wedged(g_usb);
    g_up_valid = 0;
    pthread_mutex_lock(&g_link_m);
    g_sta_joined = 0;
    g_lease_valid = 0;
    pthread_mutex_unlock(&g_link_m);
    ap_file(0);
    {
        const unsigned char reason = (unsigned char)(g_stop ? WL_DOWN_STOP
                                                            : (health.usb_wedged || health.beacon_wedged)
                                                                  ? WL_DOWN_ERROR
                                                                  : WL_DOWN_UNPLUGGED);
        pthread_mutex_lock(&g_ap_m);
        if (g_stop || (health.beacon_wedged && !health.unplugged && !health.usb_wedged))
            ap_deauth(&g_ap, 3);   /* leaving */
        else if (g_ap.sta.state) {
            unsigned char b[8];
            memcpy(b, g_ap.sta.mac, 6);
            b[6] = 0;
            b[7] = 1;
            link_send(WL_STA_LEFT, b, 8);
            memset(&g_ap.sta, 0, sizeof(g_ap.sta));
        }
        pthread_mutex_unlock(&g_ap_m);
        link_send(WL_LINK_DOWN, &reason, 1);
    }
    say("wifi: access point down (%s)", g_stop ? "stopping"
                                               : health.usb_wedged    ? "USB transfer wedged"
                                               : health.beacon_wedged ? "beacon queue wedged"
                                                                      : "the stick is gone");
    tx_stop(&tx, &tx_on);
    g_rx_run = 0;
    if (rx_on)
        pthread_join(rx, 0);
    rx_on = 0;
    rc = (health.usb_wedged || health.beacon_wedged) ? -1 : 0;
out:
    tx_stop(&tx, &tx_on);
    if (rx_on) {   /* the sending thread could not be made */
        g_rx_run = 0;
        pthread_join(rx, 0);
    }
    if (g_rtw88)
        rtw88_nbt_stop();
    else {
        g_chip->stop(&g_sc);
        free(g_sc.sc_priv);
        g_sc.sc_priv = 0;
    }
    left = wusb_close(g_usb);
    g_usb = 0;
    *need_exit = wifi_health_need_exit(&health, left);
    return rc;
}

/* ---- the head unit's own module ---- */

static unsigned char g_phone[6];
static long long g_phone_ms;   /* its last frame; 0: no phone */

static void phone_left(unsigned reason)
{
    unsigned char b[8];
    char m[18];
    if (!g_phone_ms)
        return;
    g_phone_ms = 0;
    say("wifi: station %s gone (reason %u)", mac_text(g_phone, m), reason);
    pthread_mutex_lock(&g_link_m);
    g_sta_joined = 0;
    g_lease_valid = 0;
    pthread_mutex_unlock(&g_link_m);
    memcpy(b, g_phone, 6);
    b[6] = 0;
    b[7] = (unsigned char)reason;
    link_send(WL_STA_LEFT, b, 8);
}

/* a frame from the air: its sender is through WPA2 (the module's part), so the first one is "joined". A second phone on the
 * network gets its address too, but is "the phone" only once the first has been silent for 10 s */
static void onboard_frame(const unsigned char* f, unsigned n)
{
    const long long t = ms_now();
    char m[18];
    if (f[12] == 0x88 && f[13] == 0x8e)   /* EAPOL: the module's own business */
        return;
    ++g_rx_frames;
    if (!g_phone_ms || (memcmp(g_phone, f + 6, 6) && t - g_phone_ms > 10000)) {
        memcpy(g_phone, f + 6, 6);
        g_phone_ms = t;
        say("wifi: station %s on the network", mac_text(g_phone, m));
        pthread_mutex_lock(&g_link_m);
        memcpy(g_sta_mac, g_phone, 6);
        g_sta_joined = 1;
        pthread_mutex_unlock(&g_link_m);
        link_send(WL_STA_JOINED, g_phone, 6);
    } else if (!memcmp(g_phone, f + 6, 6))
        g_phone_ms = t;
    ap_to_stack(0, f, n);
}

static int run_onboard(const struct wifi_conf* conf)
{
    unsigned char mac[6], reason;
    unsigned channel = 0;
    char m[18];
    int rc = 0;
    long long next_stats = ms_now() + 30000;
    g_rx_frames = g_write_failed = 0;
    g_phone_ms = 0;
    if (onboard_start(conf, mac, &channel))
        return -1;
    before_others(19);
    dhcp_init(&g_dhcp, mac, (const unsigned char*)"\xc0\xa8\x69\x01", (const unsigned char*)"\xff\xff\xff\x00", 10, 99,
              3600);
    say("wifi: access point \"%s\" up on channel %u, BSSID %s, the head unit's own module", conf->ssid, channel,
        mac_text(mac, m));
    memset(&g_up, 0, sizeof(g_up));
    g_up.channel = channel;
    memcpy(g_up.bssid, mac, 6);
    g_up.security = 2;
    snprintf(g_up.ssid, sizeof(g_up.ssid), "%s", conf->ssid);
    snprintf(g_up.passphrase, sizeof(g_up.passphrase), "%s", conf->passphrase);
    memcpy(g_up.ip, "\xc0\xa8\x69\x01", 4);
    memcpy(g_up.netmask, "\xff\xff\xff\x00", 4);
    g_up_valid = 1;
    ap_file(1);
    link_up_send();
    while (!g_stop && (rc = onboard_read(onboard_frame)) >= 0) {
        const long long t = ms_now();
        if (g_phone_ms && t - g_phone_ms > 120000)
            phone_left(4);   /* inactivity */
        if (t >= next_stats) {
            next_stats = t + 30000;
            say("wifi: %llu frames in, %llu dropped (buffer full), %llu not sent; station %s", g_rx_frames, onboard_dropped(),
                g_write_failed, g_phone_ms ? "connected" : "none");
            if (!g_rx_frames)   /* a station in this list but no frames: the interface's driver hands none to BPF */
                onboard_stations();
        }
    }
    phone_left(3);
    g_up_valid = 0;
    ap_file(0);
    reason = (unsigned char)(g_stop ? WL_DOWN_STOP : WL_DOWN_ERROR);
    link_send(WL_LINK_DOWN, &reason, 1);
    say("wifi: access point down (%s)", g_stop ? "stopping" : "the module's interface failed");
    onboard_stop();
    return rc < 0 ? -1 : 0;
}

static int usage(void)
{
    fprintf(stderr, "usage: nbt_wifi [--conf FILE] [--firmware FILE] [--socket PATH] [--probe | --onboard | "
                    "--onboard-probe]\n");
    return 2;
}

int main(int argc, char** argv)
{
    const char* conf_path = WIFI_CONF_FILE;
    const char* fw_path = 0;
    struct wifi_conf conf;
    char err[200];
    unsigned char* fw[WUSB_DRIVERS] = {0};
    unsigned fw_size[WUSB_DRIVERS] = {0};
    int i, probe = 0, waiting_said = 0, exit_code = 0;
    long long seen = 0;   /* when the stick was found */
    const char* since = getenv("NBT_STICK_SINCE");
    long long first = since ? atoll(since) : 0;   /* when native_service saw it, for the first one found (<= 0: not known) */
    pthread_t lt, lw;
    setvbuf(stdout, 0, _IOLBF, 0);
    for (i = 1; i < argc; ++i) {
        const char* v = i + 1 < argc ? argv[i + 1] : 0;
        if (!strcmp(argv[i], "--conf") && v) {
            conf_path = v;
            ++i;
        } else if (!strcmp(argv[i], "--firmware") && v) {
            fw_path = v;
            ++i;
        } else if (!strcmp(argv[i], "--socket") && v) {
            g_socket = v;
            ++i;
        } else if (!strcmp(argv[i], "--probe"))
            probe = 1;
        else if (!strcmp(argv[i], "--onboard"))
            g_onboard = 1;
        else if (!strcmp(argv[i], "--onboard-probe"))
            return onboard_present() ? 0 : 1;
        else
            return usage();
    }
    signal(SIGTERM, stopped);
    signal(SIGINT, stopped);
    signal(SIGPIPE, SIG_IGN);
    if (probe) {
        const struct wusb_id* id;
        if (wusb_start())
            return 1;
        sleep(2);
        id = wusb_present();
        printf("%s\n", id ? id->name : "no stick");
        wusb_stop();
        return id ? 0 : 1;
    }
    if (wifi_disabled()) {
        say("wifi: switched off (NBT_WIFI=0)");
        return 3;
    }
    if (wifi_conf_load(conf_path, WIFI_PSK_FILE, &conf, err, sizeof(err))) {
        say("wifi: %s: %s", conf_path, err);
        return 1;
    }
    if (!conf.ssid[0]) {
        char vin7[8];
        vin7_get(vin7);
        if (!vin7[0])
            say("wifi: the car's VIN is not known");
        wifi_ssid_auto(&conf, vin7);
    }
    if (!conf.passphrase[0] && make_passphrase(conf.passphrase, sizeof(conf.passphrase)))
        return 1;
    if (g_onboard)
        say("wifi: \"%s\", the head unit's own module (%s)", conf.ssid, conf_path);
    else
        say("wifi: \"%s\", channel %u, country %s (%s)", conf.ssid, conf.channel, conf.country, conf_path);
    if (pthread_create(&lw, 0, link_writer, 0) || pthread_create(&lt, 0, link_thread, 0))
        return 1;
    if (g_onboard) {
        int wait = 10;   /* s; longer each time up to 5 minutes: every try is some 15 lines in the log */
        while (!g_stop)
            if (run_onboard(&conf)) {
                for (i = 0; i < wait * 5 && !g_stop; ++i)
                    usleep(200000);
                wait = wait < 150 ? wait * 2 : 300;
            }
        link_flush();
        unlink(g_socket);
        unlink(WIFI_AP_FILE);
        say("wifi: stopped");
        return 0;
    }
    if (wusb_start())
        return 1;
    while (!g_stop) {
        const struct wusb_id* id = wusb_present();
        if (!id) {
            seen = 0;
            if (!waiting_said) {
                const struct wusb_id* stick;
                for (stick = WUSB_IDS; stick->vendor; ++stick)
                    say("wifi: waiting for a stick, supported %04x:%04x %s", stick->vendor, stick->product, stick->name);
                waiting_said = 1;
            }
            usleep(500000);
            continue;
        }
        waiting_said = 0;
        if (!seen) {
            const long long now = ms_now();
            seen = first > 0 ? first : now;
            first = 0;
            if (id->driver != WUSB_RTL8821AU)
                say("wifi: %s found, started in %lld s (after BMW's media launcher has reset it)", id->name,
                    now - seen < LAUNCHER_MS ? (seen + LAUNCHER_MS - now + 999) / 1000 : 0);
        }
        if (!fw[id->driver] && !(fw[id->driver] = load_firmware(fw_path, id->driver, &fw_size[id->driver])))
            return 1;
        if (id->driver != WUSB_RTL8821AU && ms_now() - seen < LAUNCHER_MS) {
            usleep(100000);
            continue;
        }
        {
            int need_exit = 0;
            const int rrc = run(&conf, fw[id->driver], fw_size[id->driver], id, &need_exit);
            if (need_exit && !g_stop) {
                say("wifi: exiting so the USB stack starts fresh on the next run");
                exit_code = 1;
                break;
            }
            if (rrc && !g_stop)
                sleep(3);   /* a failed start: again in a moment (the stick may still be settling) */
            else if (!g_stop)
                sleep(1);
        }
    }
    link_flush();
    wusb_stop();
    unlink(g_socket);
    unlink(WIFI_AP_FILE);
    say("wifi: stopped");
    return exit_code;
}
