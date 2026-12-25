/* nbt_wifi: the access point - one station (the iPhone), WPA2-PSK with CCMP, 802.11a/g + HT 20 MHz, WMM, no
 * aggregation (block ack requests are declined), legacy power save (TIM, PS-Poll). No I/O of its own: frames go out
 * and events up through struct ap_io (nbt_wifi.c on the stick, test_wifi_host.c with synthetic frames).
 * SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu
 * (license and the section 7 permission for the head unit's libraries: NOTICE.md, "GPLv3 parts")
 */
#ifndef NBT_WIFI_AP_H
#define NBT_WIFI_AP_H

struct ap_cfg {
    char ssid[33];
    char passphrase[64];
    char country[3];
    unsigned channel;           /* 36 (5 GHz) or 1..13 */
    unsigned char bssid[6];
    unsigned beacon_tu;         /* the beacon interval (100) */
    int ht_40;                  /* 40 MHz HT40+ (ch 36+40) on 2x2 RTL8812BU */
    int ht_2ss;                 /* 2 spatial streams (MCS 0..15) on 2x2 RTL8812BU */
};

enum { AP_JOINED = 1,     /* associated (WPA2 starts) */
       AP_CONNECTED,      /* the 4-way handshake is done: data flows */
       AP_LEFT,           /* disassociated / deauthenticated / timed out: reason in the event */
       AP_BEACON_CHANGED  /* the beacon changed (TIM): push ap_beacon() into the chip again */
};

/* the frame's rate for the chip (RTWN_RIDX_*: 4 = OFDM 6 Mbit/s, 11 = OFDM 54, 12 + n = HT MCS n) */
#define AP_RATE_OFDM6 4
#define AP_RATE_OFDM54 11
#define AP_RATE_MCS(n) (12 + (n))

struct ap_io {
    void* ctx;
    /* an 802.11 frame out (header first, no FCS): mgmt 1 = a management frame, mcast 1 = no ACK; rate; sgi = short
     * guard interval; 0, -1 */
    int (*send)(void* ctx, const unsigned char* frame, unsigned n, int mgmt, int mcast, unsigned rate, int sgi);
    void (*to_stack)(void* ctx, const unsigned char* eth, unsigned n);   /* an Ethernet frame from the station */
    void (*event)(void* ctx, int ev, const unsigned char mac[6], unsigned arg);   /* AP_*; arg: AID / reason */
    void (*log)(void* ctx, const char* text);
    void (*random)(void* ctx, unsigned char* out, unsigned n);
    long long (*now_ms)(void* ctx);
    void (*wake)(void* ctx);   /* with ap.queued: ap_tx_take() may have something now (the sending thread's signal) */
};

#define AP_PSQ 64   /* frames kept for a dozing station */

/* Data frames through a queue of our own (ap.queued, since 2026-12-24; for a chip that reports what became of each frame,
 * the RTL8188EU). A thread takes them one by one (ap_tx_take()), at most AP_WINDOW are in the chip, and the chip's reports
 * (ap_tx_done()) say which arrived; the others go out again, encrypted anew. Until then a frame was given away once: the
 * phone's radio is elsewhere for some 0.1 to several seconds at times (dozing, Bluetooth on the same 2.4 GHz), and what it
 * missed was left to TCP; and when the chip was full, the sending waited up to a second, and the receiving with it. */
#define AP_TXQ 128            /* frames that wait; the oldest goes when it is full */
#define AP_WINDOW 4           /* of them in the chip */
#define AP_TX_LIFE_MS 3000    /* one that is older is not sent (again): TCP has sent it anew since */
#define AP_TX_LIFE_UDP_MS 1000   /* UDP: the microphone, clock answers, requests for lost music: of no use later */
#define AP_REPORT_MS 2500     /* no report in this time: none comes for it. 700 until 2026-12-25: with Bluetooth's contacts coming
                               * from the same phone the channel was so busy that a frame's 12 tries took up to a second, and
                               * the four in the chip 3.6 s (car); taken for lost, more went into a chip that was full */
#define AP_STANDS_MS 4000     /* and no report at all in this time, the phone there: the chip does not send (ap_tx_stands()) */
#define AP_PROBE_MS 300       /* it dozes for longer than this with frames waiting: one is sent all the same, every 300 ms. It may
                               * be awake: its frame that said so can be lost behind the chip's acknowledgement, and then both
                               * waited for the other (car, 2026-12-25: 10 s, until CarPlay gave up and began again) */
struct ap_txf {
    unsigned char f[1560];    /* header, SNAP, payload: not encrypted */
    unsigned short n, hl;
    unsigned short tries;     /* times it was in the chip */
    unsigned short tag;       /* its number there (the report gives it back) */
    unsigned short life;      /* AP_TX_LIFE_*_MS */
    long long at;             /* when it came (ap_from_stack), and when it was given to the chip */
    long long sent;
};

struct ap_sta {
    int state;                       /* 0 none, 1 authenticated, 2 associated (handshake), 3 connected */
    unsigned char mac[6];
    unsigned aid;
    int qos, ht, sgi20, ht40, sgi40, ht2ss;  /* WMM, HT capabilities, 40 MHz, 2x2 MIMO */
    unsigned char rsn_ie[64];        /* the station's RSN element (association request), for message 2 */
    unsigned rsn_ie_n;
    unsigned char anonce[32], snonce[32];
    unsigned char ptk[48];
    unsigned long long replay;       /* our EAPOL-Key replay counter */
    int msg;                         /* 1: M1 sent (waiting for M2), 3: M3 sent (waiting for M4) */
    int tries;
    long long sent_ms, last_rx_ms, assoc_ms;
    unsigned long long tx_pn;
    unsigned long long rx_pn[17];    /* the last PN received per TID (0..15) and for frames without QoS (16) */
    unsigned rx_pn_valid;            /* a bit per rx_pn entry */
    unsigned seq;                    /* our QoS data sequence number (TID 0) */
    int dozing;
    struct {
        unsigned char f[1600];
        unsigned n;
    } psq[AP_PSQ];
    unsigned ps_head, ps_count;
    unsigned long long rx_frames, tx_frames, rx_bad_mic, rx_replays, ps_dropped;
    unsigned long long rx_pn_max, rx_missed;   /* the highest PN taken; PNs below it not taken (lost on the way) */
    unsigned long long dozes;        /* how often it said that it dozes now */
    long long rx_gap;                /* the longest time without a frame from it, ms (nbt_wifi's statistics put it to 0) */
    unsigned long long rx_retried;   /* its data frames that came at the second try or later */
    long long doze_since, doze_ms, doze_max;   /* since when it dozes; ms it dozed in all; the longest (put to 0 as rx_gap) */
    /* the queue (struct ap_txf above): rings of numbers into ap.txf */
    unsigned short wait[AP_TXQ], again[AP_WINDOW], chip[AP_WINDOW], spare[AP_TXQ + AP_WINDOW];
    unsigned wait_at, wait_n, again_at, again_n, chip_at, chip_n, spare_n;
    int poll;                        /* a PS-Poll: one frame although it dozes */
    int probing;                     /* the frame in the chip looks whether it is awake (AP_PROBE_MS); arrived: the next one */
    long long probe_at;              /* the next such look not before */
    unsigned long long tx_awake;     /* frames that arrived although it dozes, as we know it */
    unsigned misses;                 /* frames in a row that did not arrive; */
    long long hold;                  /* then nothing is sent until here, or until it is heard */
    unsigned lost_row, heard_row;    /* since the last frame that arrived: frames that did not, frames from it */
    unsigned long long tx_again, tx_old, tx_tries, tx_done, tx_unknown;   /* sent again; given up; the chip's tries and
                                                                             the frames they are of; without a report */
    long long tx_wait;               /* the longest time from ap_from_stack to its arrival, ms (put to 0 as rx_gap) */
};

struct ap {
    struct ap_cfg cfg;
    struct ap_io io;
    unsigned char pmk[32];
    unsigned char gtk[16];
    unsigned long long gtk_pn;
    unsigned char rsn_ie[22];        /* ours */
    int five_ghz;
    struct ap_sta sta;               /* one station */
    int tim_bit;                     /* the TIM in the beacon has the station's AID set */
    int queued;                      /* data frames go through the queue (nbt_wifi sets it before the start) */
    int no_reports;                  /* the chip gives none: every frame counts as arrived once it is in the chip */
    int distrust;                    /* its reports cannot be right: as if it gave none, */
    long long distrust_till;         /* for a minute; when they are wrong again, for an hour */
    unsigned distrusted;
    int ask;                         /* the frame just taken is to be reported */
    int tags;                        /* its reports give the frame's number back (else: in the order of sending) */
    unsigned odd;                    /* reports in a row with a number that no frame has */
    unsigned unreported;             /* frames in a row without a report in AP_REPORT_MS */
    unsigned long long reports;      /* reports since the start */
    long long reported;              /* the last one, or since when a frame waits for one */
    unsigned tag;                    /* the last one given */
    struct ap_txf txf[AP_TXQ + AP_WINDOW];
    unsigned long long rx_mgmt, rx_data, rx_other;
};

int ap_init(struct ap* ap, const struct ap_cfg* cfg, const struct ap_io* io);   /* 0, -1 (PMK) */
unsigned ap_beacon(struct ap* ap, unsigned char* out, unsigned size);            /* the beacon frame: its length */
void ap_rx(struct ap* ap, const unsigned char* frame, unsigned n);                /* an 802.11 frame from the air */
void ap_from_stack(struct ap* ap, const unsigned char* eth, unsigned n);          /* an Ethernet frame to send */
void ap_tick(struct ap* ap);   /* every 100 ms or so: EAPOL retries, the station's silence */
/* with ap.queued: the next frame for the station into out (encrypted): its length, 0 = none now; *rate, *sgi; ap.tag: its
 * number for the chip */
unsigned ap_tx_take(struct ap* ap, unsigned char* out, unsigned size, unsigned* rate, int* sgi);
void ap_tx_done(struct ap* ap, unsigned tag, int arrived, unsigned tries);   /* the chip's report on a frame */
void ap_tx_sent(struct ap* ap);      /* the frame just taken is in the chip */
void ap_tx_back(struct ap* ap);      /* ... or did not get into it: it is the next one again */
void ap_tx_restart(struct ap* ap);   /* the chip was started again: what it had is gone */
void ap_tim(struct ap* ap);          /* every 10 ms or so: the TIM for a dozing station, frames without a report */
int ap_tx_stands(struct ap* ap);     /* the chip has frames and says nothing about any of them (AP_STANDS_MS), the phone is there */
void ap_deauth(struct ap* ap, unsigned reason);   /* the station (if any) */
#define AP_SILENCE_MS 60000   /* a station silent that long is taken as gone */

#endif
