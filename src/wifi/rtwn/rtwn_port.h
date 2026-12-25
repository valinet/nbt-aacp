/*-
 * nbt_wifi: what the FreeBSD rtwn(4) code ported in rtwn_r21au.c needs, outside FreeBSD's kernel and net80211.
 *
 * Copyright (c) 2010 Damien Bergamini <damien.bergamini@free.fr>
 * Copyright (c) 2014 Kevin Lo <kevlo@FreeBSD.org>
 * Copyright (c) 2015-2016 Andriy Voskoboinyk <avos@FreeBSD.org>
 * Copyright (C) 2026 Valentin Radu (the port: this header, from if_rtwnvar.h's softc and its inline accessors)
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE AUTHOR AND CONTRIBUTORS ``AS IS'' AND
 * ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED.  IN NO EVENT SHALL THE AUTHOR OR CONTRIBUTORS BE LIABLE
 * FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
 * DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS
 * OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
 * HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
 * LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY
 * OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
 * SUCH DAMAGE.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Source: FreeBSD sys/dev/rtwn (freebsd-src main, commit c87fbaa73f68, 2026-12-14). Only the RTL8821AU on USB, one
 * port (vap 0) in hostap mode, software crypto, a 20 MHz channel. The headers included below come from the same
 * commit: the build downloads them (scripts/wifi_deps.py) and applies patches/freebsd-rtwn-headers.patch.
 */
#ifndef NBT_WIFI_RTWN_PORT_H
#define NBT_WIFI_RTWN_PORT_H

#include <errno.h>
#include <stdint.h>
#include <string.h>

/* ---- what the kernel and net80211 headers gave ---- */

struct rtwn_softc;
typedef unsigned char u_char;
/* gcc 4.4 (QNX 6.5) has no _Static_assert: an array of size -1 instead */
#define _Static_assert(e, m) extern char rtwn_static_assert[(e) ? 1 : -1]
static __inline int fls(int mask)
{
    int bit = 0;
    for (; mask; mask = (int)((unsigned)mask >> 1))
        ++bit;
    return bit;
}

#ifndef __packed
#define __packed __attribute__((packed))
#endif
#define __predict_false(x) (x)
#define NBBY 8
#define nitems(x) (sizeof(x) / sizeof((x)[0]))
#define roundup2(x, y) (((x) + ((y) - 1)) & (~((y) - 1)))
/* x86: little endian */
#define htole16(x) ((uint16_t)(x))
#define htole32(x) ((uint32_t)(x))
#define le16toh(x) ((uint16_t)(x))
#define le32toh(x) ((uint32_t)(x))
static __inline uint16_t le16dec(const void* p)
{
    const uint8_t* b = (const uint8_t*)p;
    return (uint16_t)(b[0] | b[1] << 8);
}
static __inline uint32_t le32dec(const void* p)
{
    const uint8_t* b = (const uint8_t*)p;
    return (uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
}
#define KASSERT(e, m) ((void)0)
#define RTWN_DPRINTF(...) ((void)0)
#define RTWN_ASSERT_LOCKED(sc) ((void)0)
#define RTWN_LOCK(sc) ((void)0)
#define RTWN_UNLOCK(sc) ((void)0)
#define device_printf(dev, ...) rtwn_log(__VA_ARGS__)
void rtwn_log(const char* fmt, ...) __attribute__((format(printf, 1, 2)));

#define IEEE80211_ADDR_LEN 6
#define IEEE80211_ADDR_COPY(dst, src) memcpy(dst, src, IEEE80211_ADDR_LEN)
#define IEEE80211_FC0_SUBTYPE_SHIFT 4
#define IEEE80211_FC0_SUBTYPE_ASSOC_REQ 0x00
#define IEEE80211_FC0_SUBTYPE_ASSOC_RESP 0x10
#define IEEE80211_FC0_SUBTYPE_REASSOC_REQ 0x20
#define IEEE80211_FC0_SUBTYPE_REASSOC_RESP 0x30
#define IEEE80211_FC0_SUBTYPE_PROBE_REQ 0x40
#define IEEE80211_FC0_SUBTYPE_BAR 0x80
#define IEEE80211_F_SHPREAMBLE 0x00040000

/* one 20 MHz channel: 1..13 (2.4 GHz) or 36..177 (5 GHz) */
#define IEEE80211_CHAN_2GHZ 0x00000080
#define IEEE80211_CHAN_5GHZ 0x00000100
struct ieee80211_channel {
    uint32_t ic_flags;
    uint16_t ic_freq;   /* MHz */
    uint8_t ic_ieee;
    uint8_t ic_extieee;
    uint8_t ic_vht_ch_freq1;
};
#define IEEE80211_IS_CHAN_2GHZ(c) (((c)->ic_flags & IEEE80211_CHAN_2GHZ) != 0)
#define IEEE80211_IS_CHAN_5GHZ(c) (((c)->ic_flags & IEEE80211_CHAN_5GHZ) != 0)
#define IEEE80211_IS_CHAN_VHT(c) 0
#define IEEE80211_IS_CHAN_VHT40(c) 0
#define IEEE80211_IS_CHAN_VHT80(c) 0
#define IEEE80211_IS_CHAN_HT40(c) 0
#define IEEE80211_IS_CHAN_HT40U(c) 0
#define IEEE80211_IS_CHAN_HT20(c) 1
#define IEEE80211_IS_CHAN_B(c) 0
#define IEEE80211_IS_CHAN_ANYG(c) 0

#include "if_rtwnreg.h"
#include "if_rtwn_ridx.h"
#include "if_rtwn_fw.h"
#include "r12a.h"
#include "r21a.h"
#include "r21au_reg.h"
#include "r12a_var.h"
#include "r12a_rom_image.h"
#include "r12au_tx_desc.h"
#include "r12a_rx_desc.h"
#include "r12a_fw_cmd.h"

/* ---- from if_rtwnvar.h ---- */

#define RTWN_TX_DESC_SIZE 64
#define RTWN_PHY_STATUS_SIZE 32
#define RTWN_MACID_BC 1
#define RTWN_PORT_COUNT 2
#define RTWN_VAP_ID_INVALID -1
#define RTWN_NOISE_FLOOR -95
enum { RTWN_FW_RESET_DOWNLOAD, RTWN_FW_RESET_CHECKSUM, RTWN_FW_RESET_SHUTDOWN };
enum { RTWN_CRYPTO_SW, RTWN_CRYPTO_PAIR, RTWN_CRYPTO_FULL };
#define RTWN_FLAG_CCK_HIPWR 0x01
#define RTWN_FLAG_EXT_HDR 0x02
#define RTWN_STARTED 0x08
#define RTWN_RUNNING 0x10
#define RTWN_FW_LOADED 0x20
#define RTWN_RCR_LOCKED 0x80

struct rtwn_softc {
    void* usb;                   /* the stick (nbt_wifi's wifi_usb.c) */
    volatile int gone;           /* a control transfer found the device gone */
    int sc_flags;
    struct r12a_softc* sc_priv;
    int sc_hwcrypto;
    int sc_ant;
    struct {
        uint8_t ic_macaddr[IEEE80211_ADDR_LEN];
        struct ieee80211_channel* ic_curchan;
        int ic_flags, ic_promisc, ic_allmulti;
    } sc_ic;
    /* vaps: one hostap port (id 0) */
    int nvaps, ap_vaps, bcn_vaps, mon_vaps;
    int cur_bcnq_id;
    uint16_t bcn_status_reg[RTWN_PORT_COUNT];
    unsigned bcn_check_interval;   /* us */
    uint8_t thermal_meter;
    uint8_t temp_started;          /* the chip's thermometer was started, its value is for the next call */
    uint8_t temp_lc, temp_iq;      /* its value at the last LC / IQ calibration (0: not read yet) */
    uint8_t temp_last;             /* its value one reading before */
    uint8_t temp_wait;             /* calls until a calibration may be made again */
    uint8_t temp_iq_next;          /* LC was the last one: when both are due, IQ is next */
    /* firmware */
    const char* fwname;
    int fwsig, fwver, fw_start_addr, fwsize_limit, fwcur;
    const uint8_t* fw_data;        /* the image, read by nbt_wifi from the firmware folder */
    unsigned fw_size;
    /* efuse */
    int next_rom_addr, efuse_maxlen, efuse_maplen;
    /* pages, DMA */
    int page_count, pktbuf_count, npubqpages, nhqpages, nnqpages, nlqpages, page_size;
    int rx_dma_size, ackto, txdesc_len;
    uint32_t rcr;
    int ntxchains, nrxchains;
    const struct rtwn_mac_prog* mac_prog;
    int mac_size;
    const struct rtwn_bb_prog* bb_prog;
    int bb_size;
    const struct rtwn_agc_prog* agc_prog;
    int agc_size;
    const struct rtwn_rf_prog* rf_prog;
    /* USB */
    int ntx;                       /* bulk-out pipes */
    int tx_agg_desc_num;
    /* the RTL8188EU's report on a frame sent with RTWN_TX_REPORT (rx_next: c2h 1 and rpt_ok not -1) */
    unsigned tx_tag;               /* tx_desc: the frame's number, 1..0xfff; */
    unsigned rpt_tag;              /* the report gives it back */
    int rpt_ok, rpt_tries, rpt_rate;   /* arrived 1 / not 0, how often it was tried, the last try's rate (ridx) */
    /* what the chip measured of received HT frames, added up; nbt_wifi's statistics put it to 0 */
    struct { unsigned n; int evm, snr, cfo, mcs; } phy;
    /* of the frame rx_next just gave (the RTL8188EU): its rate (ridx) and strength in dBm, also at 1-11 Mbit/s (0: not told) */
    int rx_rate, rx_dbm;
};
#define RTWN_TX_REPORT 2           /* tx_desc's mgmt: a data frame with a report (the RTL8188EU) */

/* register access (wifi_usb.c): vendor request 0x05, wValue = the address */
int rtwn_usb_write_region_1(struct rtwn_softc* sc, uint16_t addr, uint8_t* buf, int len);
int rtwn_usb_read_region_1(struct rtwn_softc* sc, uint16_t addr, uint8_t* buf, int len);
void rtwn_delay(struct rtwn_softc* sc, int usec);

static __inline uint8_t rtwn_read_1(struct rtwn_softc* sc, uint16_t addr)
{
    uint8_t v;
    return rtwn_usb_read_region_1(sc, addr, &v, 1) ? 0xff : v;
}
static __inline uint16_t rtwn_read_2(struct rtwn_softc* sc, uint16_t addr)
{
    uint8_t v[2];
    return rtwn_usb_read_region_1(sc, addr, v, 2) ? 0xffff : le16dec(v);
}
static __inline uint32_t rtwn_read_4(struct rtwn_softc* sc, uint16_t addr)
{
    uint8_t v[4];
    return rtwn_usb_read_region_1(sc, addr, v, 4) ? 0xffffffff : le32dec(v);
}
static __inline int rtwn_write_1(struct rtwn_softc* sc, uint16_t addr, uint8_t val)
{
    return rtwn_usb_write_region_1(sc, addr, &val, 1);
}
static __inline int rtwn_write_2(struct rtwn_softc* sc, uint16_t addr, uint16_t val)
{
    uint8_t v[2] = {(uint8_t)val, (uint8_t)(val >> 8)};
    return rtwn_usb_write_region_1(sc, addr, v, 2);
}
static __inline int rtwn_write_4(struct rtwn_softc* sc, uint16_t addr, uint32_t val)
{
    uint8_t v[4] = {(uint8_t)val, (uint8_t)(val >> 8), (uint8_t)(val >> 16), (uint8_t)(val >> 24)};
    return rtwn_usb_write_region_1(sc, addr, v, 4);
}
static __inline int rtwn_setbits_1(struct rtwn_softc* sc, uint16_t addr, uint8_t clr, uint8_t set)
{
    return rtwn_write_1(sc, addr, (rtwn_read_1(sc, addr) & ~clr) | set);
}
static __inline int rtwn_setbits_1_shift(struct rtwn_softc* sc, uint16_t addr, uint32_t clr, uint32_t set, int shift)
{
    return rtwn_setbits_1(sc, addr + shift, clr >> shift * NBBY, set >> shift * NBBY);
}
static __inline int rtwn_setbits_2(struct rtwn_softc* sc, uint16_t addr, uint16_t clr, uint16_t set)
{
    return rtwn_write_2(sc, addr, (rtwn_read_2(sc, addr) & ~clr) | set);
}
static __inline int rtwn_setbits_4(struct rtwn_softc* sc, uint16_t addr, uint32_t clr, uint32_t set)
{
    return rtwn_write_4(sc, addr, (rtwn_read_4(sc, addr) & ~clr) | set);
}
#define rtwn_bb_write rtwn_write_4
#define rtwn_bb_read rtwn_read_4
#define rtwn_bb_setbits rtwn_setbits_4

/* the RTL8821AU's methods (r21au_attach) as direct calls */
uint32_t r12a_c_cut_rf_read(struct rtwn_softc* sc, int chain, uint8_t addr);
void r12a_rf_write(struct rtwn_softc* sc, int chain, uint8_t addr, uint32_t val);
#define rtwn_rf_read r12a_c_cut_rf_read
#define rtwn_rf_write r12a_rf_write
static __inline void rtwn_rf_setbits(struct rtwn_softc* sc, int chain, uint8_t addr, uint32_t clr, uint32_t set)
{
    rtwn_rf_write(sc, chain, addr, (rtwn_rf_read(sc, chain, addr) & ~clr) | set);
}

/* ---- rtwn_r21au.c: the stick, as rtwn_init / rtwn_run / rtwn_stop do it for one hostap vap ---- */

int rtwn_r21au_attach(struct rtwn_softc* sc);          /* softc values, power on, ROM (MAC address); 0 = ok */
int rtwn_r21au_init(struct rtwn_softc* sc, struct ieee80211_channel* c);   /* firmware, MAC/BB/RF, channel */
int rtwn_r21au_run_ap(struct rtwn_softc* sc, const uint8_t bssid[6], uint16_t intval);   /* AP mode, beacons */
int rtwn_r21au_beacon(struct rtwn_softc* sc, const uint8_t* frame, int len, int is5ghz);   /* push one into the
                                                                                            chip (beacon queue) */
void rtwn_r21au_beacon_enable(struct rtwn_softc* sc, int on);
void rtwn_r21au_stop(struct rtwn_softc* sc);
void rtwn_r21au_media_status(struct rtwn_softc* sc, int macid, int connected);   /* the firmware's MSR report */
/* one buffer (descriptor + frame) to a bulk-out pipe (wifi_usb.c): 0 = the first (management, beacons), 1 = data */
int rtwn_r21au_send(struct rtwn_softc* sc, int pipe, const uint8_t* buf, int len);
/* the Tx descriptor (40 bytes) for one frame: QSEL management or best effort, a fixed rate (RTWN_RIDX_*), retries;
 * multicast frames without ACK; hw sequence numbers for frames without QoS */
void rtwn_r21au_tx_desc(struct rtwn_softc* sc, uint8_t* desc, int len, int mgmt, int mcast, uint8_t ridx,
                        int short_gi);
/* one received frame from an Rx transfer: the frame (FCS removed) or 0; *used = bytes to skip to the next one */
const uint8_t* rtwn_r21au_rx_next(struct rtwn_softc* sc, const uint8_t* buf, int len, int* used, int* flen,
                                  int* rssi, int* c2h);

/* one chip's port, for nbt_wifi: the functions above (tx_desc: the frame is already behind the descriptor, sc->txdesc_len
 * bytes after its start, with room for 8 more; it returns the bytes to send) */
struct rtwn_chip {
    int (*attach)(struct rtwn_softc* sc);
    int (*init)(struct rtwn_softc* sc, struct ieee80211_channel* c);
    int (*run_ap)(struct rtwn_softc* sc, const uint8_t bssid[6], uint16_t intval);
    int (*beacon)(struct rtwn_softc* sc, const uint8_t* frame, int len, int is5ghz);
    void (*beacon_enable)(struct rtwn_softc* sc, int on);
    void (*stop)(struct rtwn_softc* sc);
    void (*media_status)(struct rtwn_softc* sc, int macid, int connected);
    int (*tx_desc)(struct rtwn_softc* sc, uint8_t* desc, int len, int mgmt, int mcast, uint8_t ridx, int short_gi);
    const uint8_t* (*rx_next)(struct rtwn_softc* sc, const uint8_t* buf, int len, int* used, int* flen, int* rssi,
                              int* c2h);
    /* for the running access point, every 2 s; 0: this port has none (the RTL8821AU) */
    /* calibrates again when the chip got warmer or colder: RTWN_TEMP_*. idle 1: no phone, at once; 0: a phone, only says that
     * it is due; 2: a phone, and this is a good moment: what is due */
    int (*temp)(struct rtwn_softc* sc, int idle);
    int (*check)(struct rtwn_softc* sc, int start);  /* start: notes the settings; else: how many had changed (put back),
                                                        -1: the chip has to be started again */
    unsigned (*heard)(struct rtwn_softc* sc, int what);   /* the chip's counter 0..15 of what it received (RTWN_HEARD_*):
                                                             16 bits, since its start; for the log */
    void (*gain)(struct rtwn_softc* sc, int gain);   /* the gain a frame's reception begins with, RTWN_GAIN_* (dB): the more, the
                                                        less it hears */
};
#define RTWN_GAIN_START 0x20   /* after init(): the weakest frames are heard */
#define RTWN_GAIN_DBM(g) ((g) - 110)   /* a frame of this strength fits without any change of the gain */
#define RTWN_TEMP_VALUE 0xff   /* temp()'s result: the temperature (the chip's own steps; 0: not read this time) */
#define RTWN_TEMP_LC 0x100     /* ... | the LC calibration was made again */
#define RTWN_TEMP_IQ 0x200     /* ... | the IQ calibration was made again */
#define RTWN_TEMP_DUE 0x400    /* ... | one is due */
#define RTWN_HEARD_FULL 10     /* frames it had no room for: its receive memory was full */
#define RTWN_HEARD_OFDM_BAD 1  /* what it took for a frame and could not read: at 6-54 Mbit/s, */
#define RTWN_HEARD_OFDM_NONE 2 /* ... not even its beginning, */
#define RTWN_HEARD_CCK_NONE 5  /* ... the same at 1-11 */
extern const struct rtwn_chip RTWN_R21AU;   /* rtwn_r21au.c: RTL8821AU */
extern const struct rtwn_chip RTWN_R88EU;   /* rtwn_r88eu.c: RTL8188EU / RTL8188EUS (2.4 GHz only) */

#endif
