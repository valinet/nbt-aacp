/* nbt_wifi: the access point (wifi_ap.h).
 * SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu
 * (license and the section 7 permission for the head unit's libraries: NOTICE.md, "GPLv3 parts")
 *
 * Written from IEEE Std 802.11-2016 (frame formats 9.3 / 9.4, RSNA 12.6 / 12.7, CCMP 12.5.3, power save 11.2.3) and
 * WMM (Wi-Fi Alliance). Management frames, EAPOL-Key frames and the beacon go at OFDM 6 Mbit/s (2.4 GHz: CCK
 * 1 Mbit/s for the beacon, set by the chip's descriptor), data at HT MCS 7 to an HT station (short GI when it offers
 * it), else OFDM 54; the chip falls back by itself after failed tries.
 */
#include <stdio.h>
#include <string.h>
#include "wifi_ap.h"
#include "wifi_crypto.h"

#define FC_ASSOC_REQ 0x00
#define FC_ASSOC_RESP 0x10
#define FC_REASSOC_REQ 0x20
#define FC_REASSOC_RESP 0x30
#define FC_PROBE_REQ 0x40
#define FC_PROBE_RESP 0x50
#define FC_BEACON 0x80
#define FC_DISASSOC 0xa0
#define FC_AUTH 0xb0
#define FC_DEAUTH 0xc0
#define FC_ACTION 0xd0
#define FC_PSPOLL 0xa4
#define FC1_TODS 0x01
#define FC1_FROMDS 0x02
#define FC1_RETRY 0x08
#define FC1_PM 0x10
#define FC1_MOREDATA 0x20
#define FC1_PROTECTED 0x40

/* EAPOL-Key key information */
#define KI_VER2 0x0002
#define KI_PAIRWISE 0x0008
#define KI_INSTALL 0x0040
#define KI_ACK 0x0080
#define KI_MIC 0x0100
#define KI_SECURE 0x0200
#define KI_ENC 0x1000
#define EK_HDR 99   /* EAPOL header (4) + key descriptor up to the key data length (95) */

static const unsigned char BCAST[6] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
static const unsigned char SNAP[6] = {0xaa, 0xaa, 0x03, 0x00, 0x00, 0x00};

static void say(struct ap* ap, const char* fmt, ...) __attribute__((format(printf, 2, 3)));
#include <stdarg.h>
static void say(struct ap* ap, const char* fmt, ...)
{
    char b[300];
    va_list a;
    va_start(a, fmt);
    vsnprintf(b, sizeof(b), fmt, a);
    va_end(a);
    if (ap->io.log)
        ap->io.log(ap->io.ctx, b);
}

static const char* mac_text(const unsigned char* m, char* b)
{
    sprintf(b, "%02x:%02x:%02x:%02x:%02x:%02x", m[0], m[1], m[2], m[3], m[4], m[5]);
    return b;
}

static long long now(struct ap* ap)
{
    return ap->io.now_ms(ap->io.ctx);
}

static void put16le(unsigned char* p, unsigned v)
{
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
}

static unsigned get16le(const unsigned char* p)
{
    return (unsigned)p[0] | (unsigned)p[1] << 8;
}

static void put16be(unsigned char* p, unsigned v)
{
    p[0] = (unsigned char)(v >> 8);
    p[1] = (unsigned char)v;
}

static unsigned get16be(const unsigned char* p)
{
    return (unsigned)p[0] << 8 | p[1];
}

/* ---- information elements ---- */

static unsigned ie(unsigned char* p, unsigned at, unsigned id, const void* v, unsigned n)
{
    p[at] = (unsigned char)id;
    p[at + 1] = (unsigned char)n;
    if (n)
        memcpy(p + at + 2, v, n);
    return at + 2 + n;
}

static unsigned rates_ies(struct ap* ap, unsigned char* p, unsigned at)
{
    static const unsigned char a[] = {0x8c, 0x12, 0x98, 0x24, 0xb0, 0x48, 0x60, 0x6c};    /* 6* 9 12* 18 24* 36 48 54 */
    static const unsigned char g[] = {0x82, 0x84, 0x8b, 0x96, 0x0c, 0x12, 0x18, 0x24};    /* 1* 2* 5.5* 11* 6 9 12 18 */
    return ap->five_ghz ? ie(p, at, 1, a, sizeof(a)) : ie(p, at, 1, g, sizeof(g));
}

static unsigned ext_rates_ie(struct ap* ap, unsigned char* p, unsigned at)
{
    static const unsigned char gx[] = {0x30, 0x48, 0x60, 0x6c};
    return ap->five_ghz ? at : ie(p, at, 50, gx, sizeof(gx));
}

static unsigned ht_ies(struct ap* ap, unsigned char* p, unsigned at)
{
    unsigned char cap[26], op[22];
    const int use40 = ap->cfg.ht_40 && ap->five_ghz && ap->cfg.channel == 36;
    unsigned cap_info = 0x000c | 0x0020;   /* SM power save disabled, short GI at 20 MHz */
    if (use40)
        cap_info |= 0x0002 | 0x0040;       /* 20/40 MHz + short GI at 40 MHz */
    memset(cap, 0, sizeof(cap));
    put16le(cap, cap_info);
    cap[2] = 0x03;                         /* A-MPDU: 64 KiB, no spacing */
    cap[3] = 0xff;                         /* MCS 0..7 received */
    if (ap->cfg.ht_2ss)
        cap[4] = 0xff;                     /* MCS 8..15 received (2x2 MIMO) */
    cap[15] = 0x01;                        /* the Tx MCS set is defined (= the Rx set) */
    at = ie(p, at, 45, cap, sizeof(cap));
    memset(op, 0, sizeof(op));
    op[0] = (unsigned char)ap->cfg.channel;   /* primary channel */
    if (use40)
        op[1] = 0x01 | 0x04;                  /* secondary channel above (ch 40), any channel width (20/40) */
    return ie(p, at, 61, op, sizeof(op));
}

/* the WMM parameter element (the usual EDCA values: BE, BK, VI, VO) */
static unsigned wmm_ie(unsigned char* p, unsigned at)
{
    static const unsigned char w[] = {0x00, 0x50, 0xf2, 0x02, 0x01, 0x01, 0x00, 0x00,
                                      0x03, 0xa4, 0x00, 0x00, 0x27, 0xa4, 0x00, 0x00,
                                      0x42, 0x43, 0x5e, 0x00, 0x62, 0x32, 0x2f, 0x00};
    return ie(p, at, 221, w, sizeof(w));
}

static unsigned country_ie(struct ap* ap, unsigned char* p, unsigned at)
{
    unsigned char c[6];
    c[0] = (unsigned char)ap->cfg.country[0];
    c[1] = (unsigned char)ap->cfg.country[1];
    c[2] = ' ';
    if (ap->five_ghz) {
        c[3] = 36;
        c[4] = 4;
        c[5] = 23;
    } else {
        c[3] = 1;
        c[4] = (!strcmp(ap->cfg.country, "US") || !strcmp(ap->cfg.country, "CA")) ? 11 : 13;
        c[5] = 20;
    }
    return ie(p, at, 7, c, sizeof(c));
}

static unsigned capability(struct ap* ap)
{
    return 0x0001 | 0x0010 | (ap->five_ghz ? 0 : 0x0400 | 0x0020);   /* ESS, privacy; 2.4 GHz: short slot, preamble */
}

/* timestamp, interval, capability and the elements of a beacon (tim: with the TIM) or probe response */
static unsigned bss_body(struct ap* ap, unsigned char* p, int tim)
{
    unsigned at = 12;
    unsigned char ch = (unsigned char)ap->cfg.channel;
    memset(p, 0, 8);   /* the chip puts the TSF into a beacon's timestamp */
    put16le(p + 8, ap->cfg.beacon_tu);
    put16le(p + 10, capability(ap));
    at = ie(p, at, 0, ap->cfg.ssid, (unsigned)strlen(ap->cfg.ssid));
    at = rates_ies(ap, p, at);
    at = ie(p, at, 3, &ch, 1);
    if (tim) {
        unsigned char t[4] = {0, 1, 0, 0};   /* DTIM count 0, period 1, bitmap control, the bits of AIDs 0..7 */
        if (ap->tim_bit)
            t[3] = (unsigned char)(1u << ap->sta.aid);
        at = ie(p, at, 5, t, 4);
    }
    at = country_ie(ap, p, at);
    if (!ap->five_ghz) {
        unsigned char erp = 0;
        at = ie(p, at, 42, &erp, 1);
    }
    at = ie(p, at, 48, ap->rsn_ie + 2, sizeof(ap->rsn_ie) - 2);
    at = ext_rates_ie(ap, p, at);
    at = ht_ies(ap, p, at);
    return wmm_ie(p, at);
}

static unsigned mgmt_header(struct ap* ap, unsigned char* f, unsigned fc0, const unsigned char* da)
{
    f[0] = (unsigned char)fc0;
    f[1] = 0;
    f[2] = f[3] = 0;
    memcpy(f + 4, da, 6);
    memcpy(f + 10, ap->cfg.bssid, 6);
    memcpy(f + 16, ap->cfg.bssid, 6);
    f[22] = f[23] = 0;   /* the chip numbers it */
    return 24;
}

static int send_mgmt(struct ap* ap, const unsigned char* f, unsigned n)
{
    const int mcast = f[4] & 1;
    return ap->io.send(ap->io.ctx, f, n, 1, mcast, AP_RATE_OFDM6, 0);
}

static void tx_reset(struct ap* ap)
{
    struct ap_sta* s = &ap->sta;
    unsigned i;
    s->wait_n = s->again_n = s->chip_n = 0;
    s->spare_n = AP_TXQ + AP_WINDOW;
    for (i = 0; i < s->spare_n; ++i)
        s->spare[i] = (unsigned short)i;
}

int ap_init(struct ap* ap, const struct ap_cfg* cfg, const struct ap_io* io)
{
    static const unsigned char rsn[22] = {48,   20,   0x01, 0x00, 0x00, 0x0f, 0xac, 0x04, 0x01, 0x00, 0x00,
                                          0x0f, 0xac, 0x04, 0x01, 0x00, 0x00, 0x0f, 0xac, 0x02, 0x00, 0x00};
    memset(ap, 0, sizeof(*ap));
    ap->cfg = *cfg;
    ap->io = *io;
    if (!ap->cfg.beacon_tu)
        ap->cfg.beacon_tu = 100;
    ap->five_ghz = cfg->channel > 14;
    memcpy(ap->rsn_ie, rsn, sizeof(rsn));
    tx_reset(ap);
    if (wpa_pmk(cfg->passphrase, (const unsigned char*)cfg->ssid, (unsigned)strlen(cfg->ssid), ap->pmk))
        return -1;
    io->random(io->ctx, ap->gtk, 16);
    return 0;
}

unsigned ap_beacon(struct ap* ap, unsigned char* out, unsigned size)
{
    unsigned char b[512];
    unsigned n = mgmt_header(ap, b, FC_BEACON, BCAST);
    n += bss_body(ap, b + n, 1);
    if (n > size)
        return 0;
    memcpy(out, b, n);
    return n;
}

/* ---- the station ---- */

static void sta_reset(struct ap* ap)
{
    memset(&ap->sta, 0, sizeof(ap->sta));
    tx_reset(ap);
    if (ap->tim_bit) {
        ap->tim_bit = 0;
        if (ap->io.event)
            ap->io.event(ap->io.ctx, AP_BEACON_CHANGED, ap->cfg.bssid, 0);
    }
}

static void sta_left(struct ap* ap, unsigned reason, const char* why)
{
    char m[18];
    struct ap_sta* s = &ap->sta;
    unsigned char mac[6];
    if (!s->state)
        return;
    memcpy(mac, s->mac, 6);
    say(ap, "%s %s (reason %u): %llu frames in, %llu out, %llu bad MIC, %llu replays, %llu dropped while dozing",
        mac_text(mac, m), why, reason, s->rx_frames, s->tx_frames, s->rx_bad_mic, s->rx_replays, s->ps_dropped);
    sta_reset(ap);
    if (ap->io.event)
        ap->io.event(ap->io.ctx, AP_LEFT, mac, reason);
}

static void send_deauth(struct ap* ap, const unsigned char* da, unsigned reason)
{
    unsigned char f[26];
    mgmt_header(ap, f, FC_DEAUTH, da);
    put16le(f + 24, reason);
    send_mgmt(ap, f, 26);
}

void ap_deauth(struct ap* ap, unsigned reason)
{
    if (!ap->sta.state)
        return;
    send_deauth(ap, ap->sta.mac, reason);
    sta_left(ap, reason, "deauthenticated by us");
}

/* ---- data frames out ---- */

/* The rate of a data frame of n bytes. Nearly all of ours are small (acknowledgements, the controller's turns), and most of
 * a small frame's time is its preamble and the wait before it: at MCS 3 it takes some 30 us longer than at MCS 7 and gets
 * through where MCS 7 does not (Bluetooth and others on 2.4 GHz, a stick that is still cold). Only for the RTL8188EU
 * (ap.queued); the others as before. */
#define SMALL_FRAME 700
static unsigned data_rate(const struct ap* ap, unsigned n)
{
    return !ap->sta.ht ? AP_RATE_OFDM54 : ap->queued && n <= SMALL_FRAME ? AP_RATE_MCS(3) : AP_RATE_MCS(7);
}

/* ---- the queue for a chip that reports (wifi_ap.h) ---- */

static void tx_wake(struct ap* ap)
{
    if (ap->io.wake)
        ap->io.wake(ap->io.ctx);
}

static void tx_put(struct ap* ap, const unsigned char* f, unsigned n, unsigned hl)
{
    struct ap_sta* s = &ap->sta;
    struct ap_txf* t;
    unsigned i;
    if (n > sizeof(t->f))
        return;
    if (s->wait_n == AP_TXQ) {   /* full: the oldest goes */
        s->spare[s->spare_n++] = s->wait[s->wait_at];
        s->wait_at = (s->wait_at + 1) % AP_TXQ;
        --s->wait_n;
        ++s->tx_old;
    }
    i = s->spare[--s->spare_n];
    t = &ap->txf[i];
    memcpy(t->f, f, n);
    t->n = (unsigned short)n;
    t->hl = (unsigned short)hl;
    t->tries = 0;
    t->life = AP_TX_LIFE_MS;
    if (n >= hl + 28 && ((f[hl + 6] == 0x08 && f[hl + 7] == 0x00 && f[hl + 8 + 9] == 17) ||   /* SNAP, type, IPv4: UDP */
                         (f[hl + 6] == 0x86 && f[hl + 7] == 0xdd && f[hl + 8 + 6] == 17)))    /* IPv6: UDP */
        t->life = AP_TX_LIFE_UDP_MS;
    t->at = now(ap);
    s->wait[(s->wait_at + s->wait_n++) % AP_TXQ] = (unsigned short)i;
    tx_wake(ap);
}

unsigned ap_tx_take(struct ap* ap, unsigned char* out, unsigned size, unsigned* rate, int* sgi)
{
    struct ap_sta* s = &ap->sta;
    const long long t = now(ap);
    while (s->state == 3 && (s->again_n || s->wait_n) && s->chip_n < AP_WINDOW) {
        struct ap_txf* q;
        unsigned i;
        int r, probe = 0;
        if (s->dozing && !s->poll) {
            if (s->chip_n || t - s->doze_since < AP_PROBE_MS || t < s->probe_at)
                return 0;
            probe = 1;
        }
        if (s->misses && t < s->hold)   /* it is not there: a try now and then, not one after another */
            return 0;
        if (s->misses && s->chip_n)
            return 0;
        if (s->again_n) {
            i = s->again[s->again_at];
            s->again_at = (s->again_at + 1) % AP_WINDOW;
            --s->again_n;
        } else {
            i = s->wait[s->wait_at];
            s->wait_at = (s->wait_at + 1) % AP_TXQ;
            --s->wait_n;
        }
        q = &ap->txf[i];
        if (t - q->at > q->life) {
            s->spare[s->spare_n++] = (unsigned short)i;
            ++s->tx_old;
            continue;
        }
        q->f[1] &= (unsigned char)~FC1_MOREDATA;
        if (s->poll && (s->again_n || s->wait_n))
            q->f[1] |= FC1_MOREDATA;
        s->poll = 0;
        if (probe) {
            s->probing = 1;
            s->probe_at = t + AP_PROBE_MS;
        }
        r = q->n + 16u > size ? -1 : ccmp_encrypt(s->ptk + PTK_TK, q->f, q->hl, q->n, ++s->tx_pn, 0, out);
        if (r < 0) {
            s->spare[s->spare_n++] = (unsigned short)i;
            continue;
        }
        q->sent = t;
        ap->tag = ap->tag % 0xfff + 1;
        ap->ask = !ap->distrust && (!ap->no_reports || ap->tag % 16 == 0);   /* without reports: a look now and then */
        q->tag = (unsigned short)ap->tag;
        if (q->tries++)
            ++s->tx_again;
        if (!s->chip_n && !ap->unreported)
            ap->reported = t;   /* from now on a report is waited for */
        s->chip[(s->chip_at + s->chip_n++) % AP_WINDOW] = (unsigned short)i;
        *rate = data_rate(ap, (unsigned)r);
        *sgi = s->ht && s->sgi20;
        return (unsigned)r;
    }
    return 0;
}

/* the oldest frame in the chip is over: arrived 1, 0 = not (it goes out again), -1 = not known */
static void tx_over(struct ap* ap, int arrived)
{
    struct ap_sta* s = &ap->sta;
    const long long t = now(ap);
    struct ap_txf* q;
    unsigned i;
    if (!s->chip_n)
        return;   /* a report on a frame of before (the station joined again, the chip was started again) */
    i = s->chip[s->chip_at];
    s->chip_at = (s->chip_at + 1) % AP_WINDOW;
    --s->chip_n;
    q = &ap->txf[i];
    if (s->probing && arrived <= 0)
        s->probing = 0;
    else if (s->probing && s->dozing) {   /* it is awake: the next one, till one does not arrive or it says how it is */
        ++s->tx_awake;
        s->poll = 1;
    }
    if (!arrived) {
        ++s->misses;
        ++s->lost_row;
        s->hold = t + (s->misses > 25 ? 50 : s->misses > 2 ? 20 : 0);
        s->again[(s->again_at + s->again_n++) % AP_WINDOW] = (unsigned short)i;
    } else {
        s->misses = s->lost_row = s->heard_row = 0;
        ++s->tx_frames;
        if (t - q->at > s->tx_wait)
            s->tx_wait = t - q->at;
        s->spare[s->spare_n++] = (unsigned short)i;
    }
    tx_wake(ap);
}

void ap_tx_done(struct ap* ap, unsigned tag, int arrived, unsigned tries)
{
    struct ap_sta* s = &ap->sta;
    unsigned k = 0;
    if (ap->distrust)
        return;
    if (ap->no_reports)
        say(ap, "reports on the frames sent again");
    ap->no_reports = 0;
    ap->unreported = 0;
    ++ap->reports;
    ap->reported = now(ap);
    while (k < s->chip_n && ap->txf[s->chip[(s->chip_at + k) % AP_WINDOW]].tag != tag)
        ++k;
    if (k < s->chip_n) {
        ap->tags = 1;
        ap->odd = 0;
    } else if (!s->chip_n || (ap->tags && ++ap->odd < 6))
        return;   /* a frame of before (the station joined again) */
    else {
        ap->tags = 0;   /* the chip does not give the numbers back: the oldest */
        k = 0;
    }
    for (; k; --k) {   /* older ones, and no report came */
        ++s->tx_unknown;
        tx_over(ap, -1);
    }
    s->tx_tries += tries;
    ++s->tx_done;
    tx_over(ap, arrived != 0);
    /* Nothing arrives, says the chip, for frame after frame, and the phone is heard all the time. The meaning of its reports is
     * known from others' drivers only: better none than the same frames for ever. */
    if (s->lost_row >= 40 && s->heard_row >= 80) {
        ap->distrust = ap->no_reports = 1;
        ap->distrust_till = now(ap) + (ap->distrusted++ ? 3600000 : 60000);
        say(ap, "none of %u frames arrived, the chip says, but the phone is there: on without its reports", s->lost_row);
        while (s->chip_n)
            tx_over(ap, -1);
    }
}

void ap_tx_sent(struct ap* ap)
{
    if (ap->no_reports)   /* nothing more is heard of it */
        tx_over(ap, -1);
}

void ap_tx_back(struct ap* ap)
{
    struct ap_sta* s = &ap->sta;
    unsigned i;
    if (!s->chip_n)
        return;
    i = s->chip[(s->chip_at + --s->chip_n) % AP_WINDOW];
    s->again_at = (s->again_at + AP_WINDOW - 1) % AP_WINDOW;
    s->again[s->again_at] = (unsigned short)i;
    ++s->again_n;
}

int ap_tx_stands(struct ap* ap)
{
    const struct ap_sta* s = &ap->sta;
    const long long t = now(ap);
    return ap->queued && !ap->no_reports && !ap->distrust && ap->reports > 50 && s->state == 3 &&
           (s->chip_n || ap->unreported) && t - ap->reported > AP_STANDS_MS && t - s->last_rx_ms < 1000;
}

void ap_tx_restart(struct ap* ap)
{
    ap->unreported = 0;
    ap->reported = now(ap);
    while (ap->sta.chip_n)
        ap_tx_back(ap);
    ap->sta.misses = 0;
}

/* The TIM is set when the station has dozed for a moment with frames waiting: most dozes are over before the next beacon
 * (Bluetooth's turn on the same radio), and every change has to go into the chip's beacon. */
#define TIM_AFTER_MS 5
void ap_tim(struct ap* ap)
{
    struct ap_sta* s = &ap->sta;
    const long long t = now(ap);
    int want;
    if (!ap->queued)
        return;
    if (ap->distrust && t >= ap->distrust_till) {
        ap->distrust = ap->no_reports = 0;
        ap->unreported = 0;
        s->lost_row = s->heard_row = 0;
    }
    want = s->state == 3 && s->dozing && (s->again_n || s->wait_n) && t - s->doze_since >= TIM_AFTER_MS;
    if (want != ap->tim_bit) {
        ap->tim_bit = want;
        ap->io.event(ap->io.ctx, AP_BEACON_CHANGED, ap->cfg.bssid, 0);
    }
    while (s->chip_n && t - ap->txf[s->chip[s->chip_at]].sent > AP_REPORT_MS) {
        ++s->tx_unknown;
        if (++ap->unreported >= 2 * AP_WINDOW && !ap->no_reports) {
            ap->no_reports = 1;
            say(ap, "no reports on the frames sent: they go out without them");
        }
        tx_over(ap, -1);
    }
    if (s->again_n || s->wait_n)
        tx_wake(ap);   /* after a hold */
}

/* an 802.11 data frame from the DS to da (header, then SNAP + type + payload), encrypted when the keys are there;
 * queued while the station dozes */
static void send_data(struct ap* ap, const unsigned char* da, const unsigned char* sa, unsigned type,
                      const unsigned char* payload, unsigned n, int eapol)
{
    struct ap_sta* s = &ap->sta;
    /* multicast to unicast (car 2026-12-14: no mDNS answer from the iPhone): a dozing station only listens for
     * multicast right after a DTIM beacon, and ours went out whenever lwIP sent it, so it mostly missed our mDNS
     * questions. With one station, each group frame goes to it as a unicast frame under its pairwise key, through the
     * power-save queue (as hostapd's multicast_to_unicast); the IP packet inside keeps its multicast address. */
    const int to_station = (da[0] & 1) && s->state == 3;
    const int mcast = (da[0] & 1) && !to_station;
    const unsigned char* a1 = to_station ? s->mac : da;
    unsigned char f[1600], enc[1600];
    unsigned hl = 24, len;
    const unsigned char* out = f;
    unsigned out_n;
    unsigned rate;
    if (24 + 2 + 8 + n + 16 > sizeof(f))
        return;
    f[0] = (unsigned char)(s->qos && !mcast ? 0x88 : 0x08);
    f[1] = FC1_FROMDS;
    f[2] = f[3] = 0;
    memcpy(f + 4, a1, 6);
    memcpy(f + 10, ap->cfg.bssid, 6);
    memcpy(f + 16, sa, 6);
    f[22] = f[23] = 0;
    if (f[0] == 0x88) {
        f[24] = 0;   /* TID 0, normal ack */
        f[25] = 0;
        hl = 26;
    }
    memcpy(f + hl, SNAP, 6);
    put16be(f + hl + 6, type);
    memcpy(f + hl + 8, payload, n);
    len = hl + 8 + n;
    out_n = len;
    if (mcast) {
        int r;
        if (s->state < 3)
            return;   /* no station with the group key */
        r = ccmp_encrypt(ap->gtk, f, hl, len, ++ap->gtk_pn, 1, enc);
        if (r < 0)
            return;
        ap->io.send(ap->io.ctx, enc, (unsigned)r, 0, 1, AP_RATE_OFDM6, 0);
        return;
    }
    if (s->state == 3 && !eapol && ap->queued) {
        tx_put(ap, f, len, hl);
        return;
    }
    if (s->state == 3 && !eapol) {
        const int r = ccmp_encrypt(s->ptk + PTK_TK, f, hl, len, ++s->tx_pn, 0, enc);
        if (r < 0)
            return;
        out = enc;
        out_n = (unsigned)r;
    } else if (!eapol)
        return;   /* nothing but EAPOL before the keys */
    rate = eapol ? AP_RATE_OFDM6 : data_rate(ap, out_n);
    if (s->dozing) {   /* kept until a PS-Poll or the station wakes; the TIM tells it */
        unsigned slot;
        if (s->ps_count == AP_PSQ) {
            s->ps_head = (s->ps_head + 1) % AP_PSQ;
            --s->ps_count;
            ++s->ps_dropped;
        }
        slot = (s->ps_head + s->ps_count) % AP_PSQ;
        memcpy(s->psq[slot].f, out, out_n);
        s->psq[slot].n = out_n;
        ++s->ps_count;
        if (!ap->tim_bit) {
            ap->tim_bit = 1;
            ap->io.event(ap->io.ctx, AP_BEACON_CHANGED, ap->cfg.bssid, 0);
        }
        return;
    }
    ++s->tx_frames;
    ap->io.send(ap->io.ctx, out, out_n, 0, 0, rate, s->ht && s->sgi20 && !eapol);
}

/* the frames kept for the dozing station: one (PS-Poll, with More Data when more wait) or all (it woke up) */
static void ps_release(struct ap* ap, int all)
{
    struct ap_sta* s = &ap->sta;
    if (ap->queued) {
        s->poll = !all && (s->again_n || s->wait_n);
        s->misses = 0;
        tx_wake(ap);   /* the TIM: ap_tim() */
        return;
    }
    while (s->ps_count) {
        unsigned char* f = s->psq[s->ps_head].f;
        const unsigned n = s->psq[s->ps_head].n;
        s->ps_head = (s->ps_head + 1) % AP_PSQ;
        --s->ps_count;
        if (s->ps_count && !all)
            f[1] |= FC1_MOREDATA;   /* not in the CCMP AAD: no new MIC */
        ++s->tx_frames;
        ap->io.send(ap->io.ctx, f, n, 0, 0, data_rate(ap, n), s->ht && s->sgi20);
        if (!all)
            break;
    }
    if (!s->ps_count && ap->tim_bit) {
        ap->tim_bit = 0;
        ap->io.event(ap->io.ctx, AP_BEACON_CHANGED, ap->cfg.bssid, 0);
    }
}

void ap_from_stack(struct ap* ap, const unsigned char* eth, unsigned n)
{
    struct ap_sta* s = &ap->sta;
    if (n < 14)
        return;
    if (!(eth[0] & 1) && (s->state < 3 || memcmp(eth, s->mac, 6)))
        return;   /* unicast to someone not connected */
    send_data(ap, eth, eth + 6, get16be(eth + 12), eth + 14, n - 14, 0);
}

/* ---- the 4-way handshake ---- */

/* an EAPOL-Key frame of ours: key info, the key data (already wrapped), the MIC with the KCK when asked for */
static void send_eapol_key(struct ap* ap, unsigned info, const unsigned char* data, unsigned data_n, int mic)
{
    struct ap_sta* s = &ap->sta;
    unsigned char e[EK_HDR + 128];
    const unsigned body = EK_HDR - 4 + data_n;
    unsigned i;
    if (EK_HDR + data_n > sizeof(e))
        return;
    memset(e, 0, EK_HDR);
    e[0] = 2;   /* 802.1X-2004 */
    e[1] = 3;   /* EAPOL-Key */
    put16be(e + 2, body);
    e[4] = 2;   /* RSN key descriptor */
    put16be(e + 5, info);
    put16be(e + 7, 16);
    for (i = 0; i < 8; ++i)
        e[9 + i] = (unsigned char)(s->replay >> (8 * (7 - i)));
    memcpy(e + 17, s->anonce, 32);
    put16be(e + 97, data_n);
    if (data_n)   /* message 1 has none: no memcpy from a null pointer */
        memcpy(e + EK_HDR, data, data_n);
    if (mic)
        wpa_mic(s->ptk + PTK_KCK, e, EK_HDR + data_n, e + 81);
    send_data(ap, s->mac, ap->cfg.bssid, 0x888e, e, EK_HDR + data_n, 1);
    s->sent_ms = now(ap);
}

static void send_m1(struct ap* ap)
{
    struct ap_sta* s = &ap->sta;
    ++s->replay;
    s->msg = 1;
    send_eapol_key(ap, KI_VER2 | KI_PAIRWISE | KI_ACK, 0, 0, 0);
}

static void send_m3(struct ap* ap)
{
    struct ap_sta* s = &ap->sta;
    unsigned char kd[64], wrapped[72];
    unsigned n = 0;
    memcpy(kd, ap->rsn_ie, sizeof(ap->rsn_ie));
    n = sizeof(ap->rsn_ie);
    kd[n++] = 0xdd;   /* GTK KDE: key id 1, not for Tx by the station */
    kd[n++] = 22;
    kd[n++] = 0x00;
    kd[n++] = 0x0f;
    kd[n++] = 0xac;
    kd[n++] = 0x01;
    kd[n++] = 0x01;
    kd[n++] = 0x00;
    memcpy(kd + n, ap->gtk, 16);
    n += 16;
    if (n % 8 || n < 16) {   /* padding: 0xdd, then zeros */
        kd[n++] = 0xdd;
        while (n % 8 || n < 16)
            kd[n++] = 0;
    }
    if (wpa_wrap(s->ptk + PTK_KEK, kd, n, wrapped))
        return;
    ++s->replay;
    s->msg = 3;
    send_eapol_key(ap, KI_VER2 | KI_PAIRWISE | KI_INSTALL | KI_ACK | KI_MIC | KI_SECURE | KI_ENC, wrapped, n + 8, 1);
}

static void eapol_in(struct ap* ap, const unsigned char* e, unsigned n)
{
    struct ap_sta* s = &ap->sta;
    unsigned char mic[16], copy[EK_HDR + 256];
    unsigned info, data_n, i;
    unsigned long long replay = 0;
    char m[18];
    if (n < EK_HDR || e[1] != 3 || e[4] != 2 || n > sizeof(copy))
        return;
    info = get16be(e + 5);
    data_n = get16be(e + 97);
    if (EK_HDR + data_n > n || !(info & KI_MIC) || (info & KI_ACK) || !(info & KI_PAIRWISE))
        return;
    for (i = 0; i < 8; ++i)
        replay = replay << 8 | e[9 + i];
    if (replay != s->replay) {
        say(ap, "%s EAPOL-Key with replay counter %llu, %llu expected: ignored", mac_text(s->mac, m), replay,
            s->replay);
        return;
    }
    if (s->msg == 1 && !(info & KI_SECURE)) {   /* message 2 */
        memcpy(s->snonce, e + 17, 32);
        wpa_ptk(ap->pmk, ap->cfg.bssid, s->mac, s->anonce, s->snonce, s->ptk);
        memcpy(copy, e, EK_HDR + data_n);
        memset(copy + 81, 0, 16);
        wpa_mic(s->ptk + PTK_KCK, copy, EK_HDR + data_n, mic);
        if (memcmp(mic, e + 81, 16)) {
            say(ap, "%s handshake message 2: wrong MIC (the iPhone has another passphrase?)", mac_text(s->mac, m));
            return;
        }
        if (s->rsn_ie_n && (data_n < s->rsn_ie_n || memcmp(e + EK_HDR, s->rsn_ie, s->rsn_ie_n)))
            say(ap, "%s handshake message 2: its RSN element differs from the association's (going on)",
                mac_text(s->mac, m));
        say(ap, "%s handshake message 2 ok, sending 3", mac_text(s->mac, m));
        s->tries = 0;
        send_m3(ap);
    } else if (s->msg == 3 && (info & KI_SECURE)) {   /* message 4 */
        memcpy(copy, e, EK_HDR + data_n);
        memset(copy + 81, 0, 16);
        wpa_mic(s->ptk + PTK_KCK, copy, EK_HDR + data_n, mic);
        if (memcmp(mic, e + 81, 16)) {
            say(ap, "%s handshake message 4: wrong MIC", mac_text(s->mac, m));
            return;
        }
        s->msg = 0;
        s->state = 3;
        s->tx_pn = 0;
        s->rx_pn_valid = 0;
        say(ap, "%s connected (WPA2, AID %u)", mac_text(s->mac, m), s->aid);
        if (ap->io.event)
            ap->io.event(ap->io.ctx, AP_CONNECTED, s->mac, s->aid);
    }
}

/* ---- management frames in ---- */

/* the element id in the elements p[0..n): its body, *len; 0 */
static const unsigned char* find_ie(const unsigned char* p, unsigned n, unsigned id, unsigned* len)
{
    unsigned at = 0;
    while (at + 2 <= n && at + 2 + p[at + 1] <= n) {
        if (p[at] == id) {
            *len = p[at + 1];
            return p + at + 2;
        }
        at += 2 + p[at + 1];
    }
    return 0;
}

/* a vendor element with OUI + type (WMM: 00 50 f2 02) */
static int has_vendor_ie(const unsigned char* p, unsigned n, const unsigned char* oui_type)
{
    unsigned at = 0;
    while (at + 2 <= n && at + 2 + p[at + 1] <= n) {
        if (p[at] == 221 && p[at + 1] >= 4 && !memcmp(p + at + 2, oui_type, 4))
            return 1;
        at += 2 + p[at + 1];
    }
    return 0;
}

static void probe_req(struct ap* ap, const unsigned char* f, unsigned n)
{
    unsigned char r[512];
    unsigned len = 0, k;
    const unsigned char* ssid = find_ie(f + 24, n - 24, 0, &len);
    if (ssid && len && (len != strlen(ap->cfg.ssid) || memcmp(ssid, ap->cfg.ssid, len)))
        return;   /* another network */
    k = mgmt_header(ap, r, FC_PROBE_RESP, f + 10);
    k += bss_body(ap, r + k, 0);
    send_mgmt(ap, r, k);
}

static void auth_req(struct ap* ap, const unsigned char* f, unsigned n)
{
    struct ap_sta* s = &ap->sta;
    unsigned char r[30];
    unsigned alg, seq, status = 0;
    char m[18], m2[18];
    if (n < 30)
        return;
    alg = get16le(f + 24);
    seq = get16le(f + 26);
    if (seq != 1)
        return;
    if (alg != 0)
        status = 13;   /* algorithm not supported (SAE, shared key) */
    else if (s->state == 3 && memcmp(s->mac, f + 10, 6)) {
        /* Keep the WPA2 peer until it leaves or ap_tick expires it. */
        say(ap, "busy: keeping connected station, refusing another");
        status = 1;
    } else if (s->state && memcmp(s->mac, f + 10, 6)) {
        say(ap, "%s authenticates while %s is here: that one goes", mac_text(f + 10, m), mac_text(s->mac, m2));
        send_deauth(ap, s->mac, 3);
        sta_left(ap, 3, "replaced by another station");
    }
    if (!status) {
        if (s->state && !memcmp(s->mac, f + 10, 6) && s->state >= 2)
            sta_left(ap, 1, "authenticated again");
        sta_reset(ap);
        s->state = 1;
        memcpy(s->mac, f + 10, 6);
        s->last_rx_ms = now(ap);
        say(ap, "%s authenticated (open system)", mac_text(s->mac, m));
    }
    mgmt_header(ap, r, FC_AUTH, f + 10);
    put16le(r + 24, 0);
    put16le(r + 26, 2);
    put16le(r + 28, status);
    send_mgmt(ap, r, 30);
}

static void assoc_req(struct ap* ap, const unsigned char* f, unsigned n, int re)
{
    static const unsigned char WMM_OUI[4] = {0x00, 0x50, 0xf2, 0x02};
    struct ap_sta* s = &ap->sta;
    const unsigned ies = re ? 34 : 28;   /* capability, listen interval (+ current AP) */
    unsigned char r[512];
    unsigned k, len = 0, status = 0;
    const unsigned char *rsn, *ssid, *ht;
    char m[18];
    if (n < ies)
        return;
    if (!s->state || memcmp(s->mac, f + 10, 6)) {
        send_deauth(ap, f + 10, 6);   /* class 2 frame from a station not authenticated */
        return;
    }
    ssid = find_ie(f + ies, n - ies, 0, &len);
    if (!ssid || len != strlen(ap->cfg.ssid) || memcmp(ssid, ap->cfg.ssid, len))
        status = 1;
    rsn = find_ie(f + ies, n - ies, 48, &len);
    /* WPA2-PSK with CCMP: the version, the group CCMP, a pairwise CCMP, the PSK AKM somewhere in it */
    if (!status && (!rsn || len < 20 || rsn[0] != 1 || rsn[1] != 0 || memcmp(rsn + 2, "\x00\x0f\xac\x04", 4) ||
                    memcmp(rsn + 8, "\x00\x0f\xac\x04", 4) || memcmp(rsn + 14, "\x00\x0f\xac\x02", 4))) {
        status = 40;   /* invalid element */
        say(ap, "%s association without WPA2-PSK/CCMP: refused", mac_text(f + 10, m));
    }
    if (!status) {
        s->rsn_ie_n = len + 2 <= sizeof(s->rsn_ie) ? len + 2 : 0;
        if (s->rsn_ie_n)
            memcpy(s->rsn_ie, rsn - 2, s->rsn_ie_n);
        ht = find_ie(f + ies, n - ies, 45, &len);
        s->ht = ht && len >= 26;
        s->sgi20 = s->ht && (get16le(ht) & 0x0020);
        s->ht40 = s->ht && ap->cfg.ht_40 && ap->five_ghz && ap->cfg.channel == 36 && (get16le(ht) & 0x0002);
        s->sgi40 = s->ht40 && (get16le(ht) & 0x0040);
        s->ht2ss = s->ht && ap->cfg.ht_2ss && ht[4] != 0;
        s->qos = has_vendor_ie(f + ies, n - ies, WMM_OUI);
        if (s->ht && !s->qos)
            s->ht = s->ht40 = s->sgi40 = s->ht2ss = 0;   /* HT rates only with QoS */
        s->aid = 1;
        s->state = 2;
        s->assoc_ms = s->last_rx_ms = now(ap);
        ap->io.random(ap->io.ctx, s->anonce, 32);
        s->replay = 0;
    }
    k = mgmt_header(ap, r, re ? FC_REASSOC_RESP : FC_ASSOC_RESP, f + 10);
    put16le(r + k, capability(ap));
    put16le(r + k + 2, status);
    put16le(r + k + 4, status ? 0 : 0xc000 | s->aid);
    k += 6;
    k = rates_ies(ap, r, k);
    k = ext_rates_ie(ap, r, k);
    if (!status) {
        k = ht_ies(ap, r, k);
        if (s->qos)
            k = wmm_ie(r, k);
    }
    send_mgmt(ap, r, k);
    if (status)
        return;
    say(ap, "%s associated (AID %u%s%s%s), starting the WPA2 handshake", mac_text(s->mac, m), s->aid,
        s->ht40 ? ", HT40" : s->ht ? ", HT" : "", s->ht2ss ? ", 2x2" : "", s->qos ? ", WMM" : "");
    if (ap->io.event)
        ap->io.event(ap->io.ctx, AP_JOINED, s->mac, s->aid);
    s->tries = 0;
    send_m1(ap);
}

/* Block Ack (category 3): an ADDBA request is declined (status 37), so the station sends single MPDUs */
static void action(struct ap* ap, const unsigned char* f, unsigned n)
{
    unsigned char r[40];
    if (n < 24 + 9 || f[24] != 3 || f[25] != 0 || ap->sta.state < 2 || memcmp(f + 10, ap->sta.mac, 6))
        return;
    mgmt_header(ap, r, FC_ACTION, f + 10);
    r[24] = 3;          /* Block Ack */
    r[25] = 1;          /* ADDBA response */
    r[26] = f[26];      /* dialog token */
    put16le(r + 27, 37);   /* request declined */
    memcpy(r + 29, f + 27, 2);   /* block ack parameter set */
    memcpy(r + 31, f + 29, 2);   /* timeout */
    send_mgmt(ap, r, 33);
}

static void mgmt_in(struct ap* ap, const unsigned char* f, unsigned n)
{
    const unsigned sub = f[0] & 0xf0;
    ++ap->rx_mgmt;
    if (sub == FC_PROBE_REQ) {
        probe_req(ap, f, n);
        return;
    }
    if (memcmp(f + 4, ap->cfg.bssid, 6) || memcmp(f + 16, ap->cfg.bssid, 6))
        return;   /* not to us */
    if (ap->sta.state && !memcmp(f + 10, ap->sta.mac, 6))
        ap->sta.last_rx_ms = now(ap);
    switch (sub) {
    case FC_AUTH:
        auth_req(ap, f, n);
        break;
    case FC_ASSOC_REQ:
        assoc_req(ap, f, n, 0);
        break;
    case FC_REASSOC_REQ:
        assoc_req(ap, f, n, 1);
        break;
    case FC_DISASSOC:
    case FC_DEAUTH:
        if (ap->sta.state && !memcmp(f + 10, ap->sta.mac, 6))
            sta_left(ap, n >= 26 ? get16le(f + 24) : 0, sub == FC_DEAUTH ? "deauthenticated" : "disassociated");
        break;
    case FC_ACTION:
        action(ap, f, n);
        break;
    default:
        break;
    }
}

/* ---- data frames in ---- */

/* one MSDU (SNAP + type + payload) from sa to da */
static void msdu_in(struct ap* ap, const unsigned char* da, const unsigned char* sa, const unsigned char* p,
                    unsigned n, int protected_)
{
    unsigned char eth[1600];
    unsigned type;
    if (n < 8 || (memcmp(p, SNAP, 6) && memcmp(p, "\xaa\xaa\x03\x00\x00\xf8", 6)))
        return;
    type = get16be(p + 6);
    if (type == 0x888e) {
        eapol_in(ap, p + 8, n - 8);
        return;
    }
    if (!protected_ || ap->sta.state < 3)
        return;   /* only EAPOL in the clear */
    if (!(da[0] & 1) && memcmp(da, ap->cfg.bssid, 6))
        return;   /* for another station: there is none */
    if (14 + n - 8 > sizeof(eth))
        return;
    memcpy(eth, da, 6);
    memcpy(eth + 6, sa, 6);
    put16be(eth + 12, type);
    memcpy(eth + 14, p + 8, n - 8);
    ap->io.to_stack(ap->io.ctx, eth, 14 + n - 8);
}

static void data_in(struct ap* ap, const unsigned char* f, unsigned n)
{
    struct ap_sta* s = &ap->sta;
    unsigned char plain[2400];
    const unsigned hl = ieee80211_hdrlen(f, n);
    const unsigned sub = f[0] & 0xf0;
    const unsigned char* body;
    unsigned body_n;
    int prot = 0, amsdu = 0;
    ++ap->rx_data;
    if (!hl || (f[1] & 3) != FC1_TODS || memcmp(f + 4, ap->cfg.bssid, 6))
        return;
    if (!s->state || memcmp(f + 10, s->mac, 6)) {
        send_deauth(ap, f + 10, 7);   /* class 3 frame from a station not associated */
        return;
    }
    {
        const long long t = now(ap);
        if (s->state == 3 && t - s->last_rx_ms > s->rx_gap)
            s->rx_gap = t - s->last_rx_ms;
        s->last_rx_ms = t;
    }
    if (sub == 0x40 || sub == 0xc0)   /* null data, QoS null: only the power management bit */
        return;
    if (f[1] & FC1_PROTECTED) {
        unsigned long long pn = 0;
        int r;
        if (s->state < 3 || n > sizeof(plain))
            return;
        r = ccmp_decrypt(s->ptk + PTK_TK, f, hl, n, plain, &pn);
        if (r < 0) {
            ++s->rx_bad_mic;
            return;
        }
        {   /* replay counters per TID (12.5.3.4.4): frames of different TIDs may come out of PN order */
            const unsigned tid = (f[0] & 0x80) ? f[(f[1] & 3) == 3 ? 30 : 24] & 0x0f : 16;
            if ((s->rx_pn_valid >> tid & 1) && pn <= s->rx_pn[tid]) {
                ++s->rx_replays;   /* a retry we already have, or a replay */
                return;
            }
            s->rx_pn[tid] = pn;
            s->rx_pn_valid |= 1u << tid;
            /* one PN per frame the iPhone sent (retries keep theirs): a jump is frames it gave up on or we lost; a
             * lower one is a TID's frame that came after another's, counted as lost before */
            if (pn > s->rx_pn_max) {
                s->rx_missed += s->rx_pn_max ? pn - s->rx_pn_max - 1 : 0;
                s->rx_pn_max = pn;
            } else if (pn < s->rx_pn_max && s->rx_missed)
                --s->rx_missed;
        }
        body = plain + hl;
        body_n = (unsigned)r - hl;
        prot = 1;
    } else {
        body = f + hl;
        body_n = n - hl;
    }
    ++s->rx_frames;
    s->rx_retried += (f[1] & FC1_RETRY) != 0;
    if (f[0] & 0x80)
        amsdu = f[(f[1] & 3) == 3 ? 30 : 24] & 0x80;
    if (!amsdu) {
        msdu_in(ap, f + 16, f + 10, body, body_n, prot);
        return;
    }
    {   /* A-MSDU: subframes of DA, SA, length, MSDU, padded to 4 bytes */
        unsigned at = 0;
        while (at + 14 <= body_n) {
            const unsigned len = get16be(body + at + 12);
            if (at + 14 + len > body_n)
                break;
            msdu_in(ap, body + at, body + at + 6, body + at + 14, len, prot);
            at += (14 + len + 3) & ~3u;
        }
    }
}

void ap_rx(struct ap* ap, const unsigned char* f, unsigned n)
{
    struct ap_sta* s = &ap->sta;
    unsigned type;
    if (n < 10)
        return;
    type = (f[0] >> 2) & 3;
    /* the station's power management bit (11.2.3): in its management and data frames to us, also in one that came at the
     * second try only. Until 2026-12-24 those were left out: the stick had acknowledged the frame, so the iPhone took it that
     * we know it dozes (or listens on another channel), and what we sent it then was lost; or that we know it is back, and we
     * kept its frames until its next one. Without aggregation its frames come in order, so a repeated one is not older than
     * what we know. Not in a probe request: it looks for networks then, and is gone from our channel right after it. */
    if (s->state >= 2 && n >= 16 && type != 1 && f[0] != FC_PROBE_REQ && !memcmp(f + 4, ap->cfg.bssid, 6) &&
        !memcmp(f + 10, s->mac, 6)) {
        const int doze = (f[1] & FC1_PM) != 0;
        if (doze != s->dozing) {
            const long long t = now(ap);
            s->dozing = doze;
            s->probing = 0;
            s->probe_at = 0;
            s->dozes += (unsigned)doze;
            if (doze)
                s->doze_since = t;
            else {
                s->doze_ms += t - s->doze_since;
                if (t - s->doze_since > s->doze_max)
                    s->doze_max = t - s->doze_since;
                ps_release(ap, 1);
            }
        }
        ++s->heard_row;
        if (!doze && s->misses) {   /* it is back */
            s->misses = 0;
            tx_wake(ap);
        }
    }
    if (type == 0 && n >= 24)
        mgmt_in(ap, f, n);
    else if (type == 2)
        data_in(ap, f, n);
    else if (f[0] == FC_PSPOLL && n >= 16 && s->state >= 2 && !memcmp(f + 4, ap->cfg.bssid, 6) &&
             !memcmp(f + 10, s->mac, 6)) {
        s->last_rx_ms = now(ap);
        ps_release(ap, 0);
    } else
        ++ap->rx_other;
}

void ap_tick(struct ap* ap)
{
    struct ap_sta* s = &ap->sta;
    const long long t = now(ap);
    char m[18];
    if (!s->state)
        return;
    if (s->state >= 1 && t - s->last_rx_ms > AP_SILENCE_MS) {
        say(ap, "%s silent for %d s", mac_text(s->mac, m), AP_SILENCE_MS / 1000);
        ap_deauth(ap, 4);   /* inactivity */
        return;
    }
    if (s->state == 2 && (s->msg == 1 || s->msg == 3) && t - s->sent_ms > 1000) {
        if (++s->tries > 3) {
            say(ap, "%s did not answer handshake message %d", mac_text(s->mac, m), s->msg);
            ap_deauth(ap, 15);   /* 4-way handshake timeout */
            return;
        }
        say(ap, "%s handshake message %d again (%d)", mac_text(s->mac, m), s->msg, s->tries);
        if (s->msg == 1)
            send_m1(ap);
        else
            send_m3(ap);
    }
}
