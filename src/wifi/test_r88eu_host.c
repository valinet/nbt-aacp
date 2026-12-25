/* The RTL8188EU port (rtwn/rtwn_r88eu.c) on a PC, without a stick: a model of the registers the driver waits for (efuse,
 * LLT, firmware download, RF access, beacon queue), then the start for an access point, the descriptors, the received
 * frames and the stop. It shows that the port does what FreeBSD's source says, not that a real chip works with it.
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * In the work folder (scripts/wifi_deps.py has put FreeBSD's headers into src/wifi/rtwn):
 *   gcc -std=gnu99 -Wall -Isrc/wifi src/wifi/test_r88eu_host.c src/wifi/rtwn/rtwn_r88eu.c -o t && ./t rtl8188eufw.bin
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rtwn/rtwn_port.h"
#include "rtwn/r88e_reg.h"
#include "rtwn/r88e_tx_desc.h"
#include "rtwn/r88e_rx_desc.h"

static int g_bad, g_checks;
#define CHECK(c) do { ++g_checks; if (!(c)) { ++g_bad; printf("FAILED line %d: %s\n", __LINE__, #c); } } while (0)

/* ---- the chip ---- */
static uint8_t R[0x10000];
static uint32_t RF[256];
static uint8_t EF[256];
static uint8_t FWRAM[32768];
static uint16_t LLT[256];
static unsigned g_rf_read_addr;
static int g_cpu_resets, g_h2c, g_spin_us, g_temp = 24, g_lc, g_iq, g_no_drain;
static uint8_t H2C[16][8];
static uint8_t g_out[4][4096];
static int g_out_len[4], g_out_n[4], g_beacon_ok = 1;
static struct rtwn_softc sc;

static uint32_t r4(unsigned a) { return le32dec(R + a); }
static void w4(unsigned a, uint32_t v) { R[a] = v; R[a + 1] = v >> 8; R[a + 2] = v >> 16; R[a + 3] = v >> 24; }

void rtwn_log(const char* fmt, ...)
{
    va_list a;
    va_start(a, fmt);
    printf("  rtwn: ");
    vprintf(fmt, a);
    va_end(a);
}
void rtwn_delay(struct rtwn_softc* s, int us) { (void)s; g_spin_us += us; }

int rtwn_usb_read_region_1(struct rtwn_softc* s, uint16_t a, uint8_t* b, int n)
{
    (void)s;
    if (a == R92C_HSPI_READBACK(0) || a == R92C_LSSI_READBACK(0))
        w4(a, RF[g_rf_read_addr]);
    if (a == R88E_SCH_TXCMD)
        w4(a, g_no_drain ? 1 : 0);
    memcpy(b, R + a, (size_t)n);
    return 0;
}

int rtwn_usb_write_region_1(struct rtwn_softc* s, uint16_t a, uint8_t* b, int n)
{
    (void)s;
    if (a >= 0x1000 && a < 0x2000) {   /* the firmware window: the page of MCUFWDL */
        const unsigned at = MS(r4(R92C_MCUFWDL), R92C_MCUFWDL_PAGE) * 4096 + (a - 0x1000);
        CHECK(a + n <= 0x2000 && (R[R92C_MCUFWDL] & R92C_MCUFWDL_EN));
        memcpy(FWRAM + at, b, (size_t)n);
        R[R92C_MCUFWDL] |= R92C_MCUFWDL_CHKSUM_RPT;
        return 0;
    }
    if (a == R92C_HSSI_PARAM2(0) && n == 4 && !(r4(a) & R92C_HSSI_PARAM2_READ_EDGE) &&
        (le32dec(b) & R92C_HSSI_PARAM2_READ_EDGE))   /* the RF register is taken on the rising edge */
        g_rf_read_addr = MS(le32dec(b), R92C_HSSI_PARAM2_READ_ADDR);
    if (a == R92C_SYS_FUNC_EN && n == 2 && (b[1] & 4) && !(R[a + 1] & 4)) {   /* CPUEN 0 -> 1 */
        ++g_cpu_resets;
        if (r4(R92C_MCUFWDL) & R92C_MCUFWDL_RDY)
            R[R92C_MCUFWDL] |= R92C_MCUFWDL_WINTINI_RDY;
    }
    memcpy(R + a, b, (size_t)n);
    if (a <= R92C_EFUSE_CTRL && a + n > R92C_EFUSE_CTRL && n == 4) {
        const unsigned at = MS(r4(a), R92C_EFUSE_CTRL_ADDR);
        w4(a, (r4(a) & ~0xffu) | EF[at & 255] | R92C_EFUSE_CTRL_VALID);
    } else if (a == R92C_LLT_INIT) {
        LLT[MS(r4(a), R92C_LLT_INIT_ADDR)] = (uint16_t)MS(r4(a), R92C_LLT_INIT_DATA);
        w4(a, r4(a) & ~R92C_LLT_INIT_OP_M);
    } else if (a <= R92C_APS_FSMCO + 1 && a + n > R92C_APS_FSMCO + 1) {   /* the power state machine ends at once */
        w4(R92C_APS_FSMCO, (r4(R92C_APS_FSMCO) & ~(uint32_t)(R92C_APS_FSMCO_APFM_ONMAC | R92C_APS_FSMCO_APFM_OFF)) |
                               R92C_APS_FSMCO_SUS_HOST);
    } else if (a == R92C_LSSI_PARAM(0)) {
        RF[MS(r4(a), R88E_LSSI_PARAM_ADDR)] = MS(r4(a), R92C_LSSI_PARAM_DATA);
        if (MS(r4(a), R88E_LSSI_PARAM_ADDR) == R88E_RF_T_METER && RF[R88E_RF_T_METER] == R88E_RF_T_METER_START)
            RF[R88E_RF_T_METER] = (uint32_t)g_temp << 10;   /* the thermometer */
        if (MS(r4(a), R88E_LSSI_PARAM_ADDR) == R92C_RF_CHNLBW && (RF[R92C_RF_CHNLBW] & R92C_RF_CHNLBW_LCSTART)) {
            ++g_lc;
            RF[R92C_RF_CHNLBW] &= ~(uint32_t)R92C_RF_CHNLBW_LCSTART;
        }
    } else if (a == R92C_IQK_AGC_PTS && r4(a) == 0xf8000000u) {
        ++g_iq;
    } else if (a >= R92C_HMEBOX(0) && a < R92C_HMEBOX(4) && n == 4) {
        const int box = (a - R92C_HMEBOX(0)) / 4;
        memcpy(H2C[g_h2c & 15], R + a, 4);
        memcpy(H2C[g_h2c & 15] + 4, R + R88E_HMEBOX_EXT(box), 4);
        ++g_h2c;
    }
    return 0;
}

int rtwn_r21au_send(struct rtwn_softc* s, int pipe, const uint8_t* b, int n)
{
    (void)s;
    memcpy(g_out[pipe], b, (size_t)n);
    g_out_len[pipe] = n;
    ++g_out_n[pipe];
    if (!pipe && MS(le32dec(b + 4), R92C_TXDW1_QSEL) == R92C_TXDW1_QSEL_BEACON && g_beacon_ok)
        R[R92C_TDECTRL + 2] |= 1;
    return 0;
}

/* ---- the efuse: the ROM map as the chip stores it (2-byte words, a header for 8 bytes; extended for offsets > 15) ---- */
static const uint8_t MAC[6] = {0x50, 0xd4, 0xf7, 0x12, 0x34, 0x56};
static void make_efuse(void)
{
    uint8_t map[512];
    int at = 0, sec, w;
    memset(map, 0xff, sizeof(map));
    memset(map + 0x10, 0x2d, 6);   /* CCK */
    memset(map + 0x16, 0x2b, 5);   /* HT40 */
    map[0x1b] = 0xf2;              /* HT20 -1, OFDM +2 */
    map[0xb9] = 0x1f;              /* crystal */
    map[0xba] = 0x18;              /* thermal */
    map[0xc1] = 0x20;              /* board: dongle... */
    map[0xd0] = 0x4e; map[0xd1] = 0x2c; map[0xd2] = 0x02; map[0xd3] = 0x01;
    memcpy(map + 0xd7, MAC, 6);
    memset(EF, 0xff, sizeof(EF));
    for (sec = 0; sec < 64; ++sec) {
        unsigned skip = 0;
        for (w = 0; w < 4; ++w)
            if (map[sec * 8 + 2 * w] == 0xff && map[sec * 8 + 2 * w + 1] == 0xff)
                skip |= 1u << w;
        if (skip == 15)
            continue;
        if (sec < 15)
            EF[at++] = (uint8_t)(sec << 4 | skip);
        else {
            EF[at++] = (uint8_t)((sec & 7) << 5 | 0x0f);
            EF[at++] = (uint8_t)((sec >> 3) << 4 | skip);
        }
        for (w = 0; w < 4; ++w)
            if (!(skip >> w & 1)) {
                EF[at++] = map[sec * 8 + 2 * w];
                EF[at++] = map[sec * 8 + 2 * w + 1];
            }
    }
}

static int sum_ok(const uint8_t* d)
{
    uint16_t x = 0;
    int i;
    for (i = 0; i < 16; ++i)
        x ^= le16dec(d + 2 * i);
    return x == 0;   /* the checksum word makes the XOR of all 16 zero */
}

static int put_rx(uint8_t* b, const uint8_t* f, int n, uint32_t flags0, uint32_t dw3)
{
    const int total = 24 + 32 + n + 4;
    memset(b, 0, (size_t)roundup2(total, 128));
    b[0] = (uint8_t)(n + 4); b[1] = (uint8_t)((n + 4) >> 8);
    { uint32_t d0 = le32dec(b) | 4u << 16 | R92C_RXDW0_PHYST | flags0; memcpy(b, &d0, 4); }
    memcpy(b + 12, &dw3, 4);
    b[24 + 4] = (110 - 50) << 1;   /* -50 dBm */
    memcpy(b + 24 + 32, f, (size_t)n);
    return roundup2(total, 128);
}

/* the thermometer started and read; with a phone, when a calibration is due, nothing happens before the good moment (2) */
static int read_temp(const struct rtwn_chip* c, struct rtwn_softc* sc, int t, int idle)
{
    const int lc = g_lc, iq = g_iq;
    int r, now;
    g_temp = t;
    c->temp(sc, idle);
    r = c->temp(sc, idle);
    if (!(r & RTWN_TEMP_DUE))
        return r;
    if (idle || g_lc != lc || g_iq != iq)
        return -1;
    now = c->temp(sc, 2);
    return (now & RTWN_TEMP_VALUE) == (r & RTWN_TEMP_VALUE) && (g_lc != lc || g_iq != iq) ? now : -1;
}

int main(int argc, char** argv)
{
    static uint8_t fw[20000], b[8192];
    const struct rtwn_chip* c = &RTWN_R88EU;
    struct ieee80211_channel ch = {IEEE80211_CHAN_2GHZ, 2437, 6, 0, 0};
    struct ieee80211_channel ch5 = {IEEE80211_CHAN_5GHZ, 5180, 36, 0, 0};
    FILE* f = argc > 1 ? fopen(argv[1], "rb") : 0;
    int n, i, used, flen, rssi, c2h;
    const uint8_t* p;
    if (!f) {
        printf("usage: %s rtl8188eufw.bin\n", argv[0]);
        return 2;
    }
    sc.fw_size = (unsigned)fread(fw, 1, sizeof(fw), f);
    fclose(f);
    sc.fw_data = fw;
    sc.ntx = 2;
    make_efuse();
    w4(R92C_APS_FSMCO, R92C_APS_FSMCO_SUS_HOST);
    /* the IQ calibration's results: the same every time */
    w4(R92C_TX_POWER_IQK_BEFORE(0), 0x100u << 16); w4(R92C_TX_POWER_IQK_AFTER(0), 0x005u << 16);
    w4(R92C_RX_POWER_IQK_BEFORE(0), 0x0fcu << 16); w4(R92C_RX_POWER_IQK_AFTER(0), 0x003u << 16);

    CHECK(c->attach(&sc) == 0);
    CHECK(!memcmp(sc.sc_ic.ic_macaddr, MAC, 6));
    CHECK(sc.txdesc_len == 32 && sc.nhqpages == 14 && sc.nnqpages == 13 && sc.nlqpages == 0);
    CHECK(c->init(&sc, &ch5) != 0);   /* 5 GHz: refused before anything is written */
    CHECK(c->init(&sc, &ch) == 0);
    CHECK(sc.fwver != 0 && !memcmp(FWRAM, fw + 32, sc.fw_size - 32));   /* the header is not downloaded */
    CHECK(g_cpu_resets >= 1);
    for (i = 0; i < 169; ++i)
        CHECK(LLT[i] == i + 1);
    CHECK(LLT[169] == 0xff && LLT[170] == 171 && LLT[176] == 170);
    CHECK(r4(R92C_RQPN) == (142u << 16 | 14 | 0u << 8 | R92C_RQPN_LD) && R[R92C_RQPN_NPQ] == 13);
    CHECK((rtwn_read_2(&sc, R92C_TRXDMA_CTRL) & 0xfff0) == R92C_TRXDMA_CTRL_QMAP_HQ_NQ);
    CHECK(rtwn_read_2(&sc, R92C_TRXFF_BNDY + 2) == 0x23ff && R[R92C_PBP] == 0x11);
    CHECK((RF[R92C_RF_CHNLBW] & 0x3ff) == 6 && (RF[R92C_RF_CHNLBW] & 0xc00) == R88E_RF_CHNLBW_BW20);
    CHECK(R[R92C_CR] == 0xff);   /* DMA, protocol, schedule, MAC Tx / Rx */
    /* Tx power, channel 6: CCK 0x2d, OFDM 0x2b + 2, HT20 0x2b - 1 */
    CHECK(R[R92C_TXAGC_A_CCK1_MCS32 + 1] == 0x2d && r4(R92C_TXAGC_RATE18_06(0)) == 0x2d2d2d2d);
    CHECK(r4(R92C_TXAGC_MCS07_MCS04(0)) == 0x2a2a2a2a);
    /* no Tx for a macid without a link, except broadcast's (1) */
    CHECK(r4(R88E_MACID_NO_LINK) == 0xfffffffdu && r4(R88E_MACID_NO_LINK + 4) == 0xffffffffu);
    CHECK(R[R92C_TXPAUSE] == 0);

    CHECK(c->run_ap(&sc, MAC, 100) == 0);
    CHECK((R[R92C_MSR] & 3) == R92C_MSR_AP && !memcmp(R + R92C_BSSID(0), MAC, 6));
    CHECK(r4(R88E_MACID_NO_LINK) == 0xfffffffcu);
    CHECK(R[R92C_BCN_CTRL(0)] & R92C_BCN_CTRL_EN_BCN);
    CHECK(g_h2c == 1 && H2C[0][0] == 1 && H2C[0][1] == 1 && H2C[0][2] == 0);   /* MSR report: macid 0 associated */
    c->media_status(&sc, 2, 1);
    CHECK(r4(R88E_MACID_NO_LINK) == 0xfffffff8u && H2C[1][1] == 1 && H2C[1][2] == 2);

    /* the beacon */
    for (i = 0; i < 100; ++i)
        b[i] = (uint8_t)i;
    CHECK(c->beacon(&sc, b, 100, 0) == 0 && g_out_n[0] == 1 && g_out_len[0] == 132);
    CHECK(sum_ok(g_out[0]) && le16dec(g_out[0]) == 100 && g_out[0][2] == 32 && g_out[0][3] == 0x8d);
    CHECK(!memcmp(g_out[0] + 32, b, 100) && (le32dec(g_out[0] + 4) & 0x3f) == 0);
    g_beacon_ok = 0;
    R[R92C_TDECTRL + 2] = 0;
    CHECK(c->beacon(&sc, b, 100, 0) != 0);   /* not taken: an error after 5 tries */

    /* data (QoS): macid 2, best effort, MCS7 short GI, numbered in the descriptor and the header */
    for (i = 0; i < 3; ++i) {
        memset(b, 0xee, 32);
        memset(b + 32, 0x55, 200);
        b[32] = 0x88; b[33] = 0x42; b[54] = 0; b[55] = 0;
        c->tx_desc(&sc, b, 200, 0, 0, RTWN_RIDX_HT_MCS(7), 1);
        CHECK(sum_ok(b) && le16dec(b) == 200 && b[3] == 0x8c);
        CHECK(MS(le32dec(b + 4), R88E_TXDW1_MACID) == 2 && MS(le32dec(b + 4), R92C_TXDW1_QSEL) == 0);
        CHECK(MS(le32dec(b + 4), R92C_TXDW1_RAID) == R92C_RAID_11BGN && (le32dec(b + 8) & R88E_TXDW2_AGGBK));
        CHECK(le16dec(b + 14) == i && le16dec(b + 32 + 22) == i << 4);
        CHECK(MS(le32dec(b + 20), R92C_TXDW5_DATARATE) == 19 && (le32dec(b + 20) & R92C_TXDW5_SGI));
        CHECK((le32dec(b + 16) & (R92C_TXDW4_DRVRATE | R92C_TXDW4_QOS)) == (R92C_TXDW4_DRVRATE | R92C_TXDW4_QOS));
        CHECK((le32dec(b + 20) & R92C_TXDW5_RTY_LMT_ENA) && MS(le32dec(b + 20), R92C_TXDW5_RTY_LMT) == 12);
        CHECK(!(le32dec(b + 8) & R92C_TXDW2_CCX_RPT) && le16dec(b + 30) == 0);
    }
    /* the same with a report asked for, and the number that it is to give back */
    memset(b + 32, 0x55, 200);
    b[32] = 0x88;
    sc.tx_tag = 0xabc;
    c->tx_desc(&sc, b, 200, RTWN_TX_REPORT, 0, RTWN_RIDX_HT_MCS(3), 0);
    CHECK(sum_ok(b) && (le32dec(b + 8) & R92C_TXDW2_CCX_RPT) && le16dec(b + 30) == 0xabc && le16dec(b + 14) == 3);
    CHECK(MS(le32dec(b + 4), R88E_TXDW1_MACID) == 2 && MS(le32dec(b + 4), R92C_TXDW1_QSEL) == 0 &&
          MS(le32dec(b + 20), R92C_TXDW5_RTY_LMT) == 12);
    CHECK((R[R88E_TX_RPT_CTRL] & (R88E_TX_RPT1_ENA | R88E_TX_RPT2_ENA)) == R88E_TX_RPT1_ENA);
    /* a transfer never ends on a USB packet's boundary: 8 bytes between the descriptor and the frame */
    for (n = 100; n < 1600; ++n) {
        int sent, off;
        memset(b + 32, 0x5a, (size_t)n);
        b[32] = 0x88;
        sent = c->tx_desc(&sc, b, n, 0, 0, RTWN_RIDX_HT_MCS(7), 0);
        off = 32 + 8 * (int)MS(le32dec(b + 4), R92C_TXDW1_PKTOFF);
        CHECK(sent == off + n && sent % 512 != 0 && b[off] == 0x88 && b[off + n - 1] == 0x5a && sum_ok(b) &&
              le16dec(b) == n && b[2] == 32 && (off == 40) == ((n + 32) % 512 == 0));
    }
    /* management: broadcast macid, management queue, the chip's own numbers */
    memset(b + 32, 0, 100);
    b[32] = 0x50;
    c->tx_desc(&sc, b, 100, 1, 0, RTWN_RIDX_OFDM6, 0);
    CHECK(sum_ok(b) && MS(le32dec(b + 4), R88E_TXDW1_MACID) == 1 && MS(le32dec(b + 20), R92C_TXDW5_RTY_LMT) == 7);
    CHECK(MS(le32dec(b + 4), R92C_TXDW1_QSEL) == R92C_TXDW1_QSEL_MGNT && le16dec(b + 14) == R88E_TXDSEQ_HWSEQ_EN);

    /* received: two frames, one with a bad FCS, a report */
    {
        uint8_t f1[60], f2[700];
        int at = 0, end;
        for (i = 0; i < 60; ++i) f1[i] = (uint8_t)(i + 1);
        for (i = 0; i < 700; ++i) f2[i] = (uint8_t)(i * 7);
        end = put_rx(b, f1, 60, 0, 19);
        end += put_rx(b + end, f2, 700, R92C_RXDW0_CRCERR, 19);
        end += put_rx(b + end, f2, 700, 0, 19);
        end += put_rx(b + end, f1, 8, 0, 1u << R88E_RXDW3_RPT_S);
        p = c->rx_next(&sc, b, end, &used, &flen, &rssi, &c2h);
        CHECK(p && flen == 60 && !memcmp(p, f1, 60) && rssi == -50 && used == 128);
        CHECK(sc.rx_dbm == -50);
        {   /* at 1-11 Mbit/s the strength is told another way */
            uint8_t k[512];
            int e = put_rx(k, f1, 60, 0, 3);
            k[24 + 5] = 3 << 5 | 10;
            p = c->rx_next(&sc, k, e, &used, &flen, &rssi, &c2h);
            CHECK(p && flen == 60 && rssi == 0 && sc.rx_rate == 3 && sc.rx_dbm == -24);
            k[24 + 5] = 7 << 5 | 30;
            p = c->rx_next(&sc, k, e, &used, &flen, &rssi, &c2h);
            CHECK(p && sc.rx_dbm == -94);
        }
        at += used;
        p = c->rx_next(&sc, b + at, end - at, &used, &flen, &rssi, &c2h);
        CHECK(!p && !c2h && used == 768);
        at += used;
        p = c->rx_next(&sc, b + at, end - at, &used, &flen, &rssi, &c2h);
        CHECK(p && flen == 700 && !memcmp(p, f2, 700));
        at += used;
        p = c->rx_next(&sc, b + at, end - at, &used, &flen, &rssi, &c2h);
        CHECK(!p && c2h && at + used == end);
        /* reports on our frames among received ones: 8 bytes right behind the descriptor, in steps of 128 */
        memset(b, 0, 1024);
        end = put_rx(b, f1, 60, 0, 19);
        for (i = 0; i < 2; ++i, end += 128) {
            b[end] = 8;
            b[end + 13] = 1 << (R88E_RXDW3_RPT_S - 8);
            memcpy(b + end + 24, i ? "\x80\x02\x8c\0\0\x0c\x0f\xff" : "\x80\x42\x03\0\0\x10\x0a\xbc", 8);
        }
        end += put_rx(b + end, f2, 700, 0, 19);
        p = c->rx_next(&sc, b, end, &used, &flen, &rssi, &c2h);
        CHECK(p && flen == 60 && !c2h && sc.rpt_ok == -1);
        at = used;
        p = c->rx_next(&sc, b + at, end - at, &used, &flen, &rssi, &c2h);
        CHECK(!p && c2h && used == 128 && sc.rpt_ok == 1 && sc.rpt_tries == 4 && sc.rpt_rate == 16 && sc.rpt_tag == 0xabc);
        at += used;
        p = c->rx_next(&sc, b + at, end - at, &used, &flen, &rssi, &c2h);
        CHECK(!p && c2h && used == 128 && sc.rpt_ok == 0 && sc.rpt_tries == 13 && sc.rpt_rate == 12 && sc.rpt_tag == 0xfff);
        at += used;
        p = c->rx_next(&sc, b + at, end - at, &used, &flen, &rssi, &c2h);
        CHECK(p && flen == 700 && !memcmp(p, f2, 700) && sc.rpt_ok == -1 && at + used == end);
        p = c->rx_next(&sc, b + 128, 32, &used, &flen, &rssi, &c2h);   /* alone in its transfer: 32 bytes */
        CHECK(!p && c2h && used == 32 && sc.rpt_ok == 1 && sc.rpt_tag == 0xabc);
        p = c->rx_next(&sc, b + 128, 31, &used, &flen, &rssi, &c2h);   /* cut off */
        CHECK(!p && c2h && used == 31 && sc.rpt_ok == -1);
        /* any bytes: nothing outside the buffer */
        srand(1);
        for (n = 0; n < 200000; ++n) {
            const int len = 1 + rand() % 600;
            for (i = 0; i < 24; ++i) b[i] = (uint8_t)rand();
            p = c->rx_next(&sc, b, len, &used, &flen, &rssi, &c2h);
            if (used <= 0 || (p && (p < b || p + flen > b + len))) { CHECK(0); break; }
        }
    }
    /* the temperature: a call starts the thermometer, the next one reads it; the calibrations again when it has moved and
     * two readings agree, with a phone not within 20 s */
    {
        static uint8_t was[sizeof(R)];
        int r;
#define READ(t, idle) read_temp(c, &sc, t, idle)
        CHECK(c->temp(&sc, 0) == 0 && c->temp(&sc, 0) == 24 && sc.temp_lc == 24 && sc.temp_iq == 24);
        memcpy(was, R, sizeof(R));
        g_lc = g_iq = 0;
        CHECK(READ(28, 0) == 28 && READ(28, 0) == 28 && !g_lc && !g_iq);   /* 4 steps: not yet */
        r = READ(28, 1);   /* with nobody connected: both */
        CHECK(r == (28 | RTWN_TEMP_LC | RTWN_TEMP_IQ) && g_lc == 1 && g_iq >= 4 && sc.temp_lc == 28 && sc.temp_iq == 28);
        g_lc = g_iq = 0;
        CHECK(READ(33, 0) == 33 && !g_lc);   /* one reading does not count, and the last time was a moment ago */
        for (i = 0; i < 3; ++i)
            CHECK(READ(33, 0) == 33 && !g_lc);
        CHECK(READ(33, 0) == (33 | RTWN_TEMP_LC) && g_lc == 1 && !g_iq && sc.temp_lc == 33 && sc.temp_iq == 28);   /* 5: LC */
        for (i = 0; i < 4; ++i)
            CHECK(READ(36, 0) == 36 && !g_iq);
        CHECK(READ(36, 0) == (36 | RTWN_TEMP_IQ) && g_lc == 1 && g_iq >= 4 && sc.temp_lc == 33 && sc.temp_iq == 36);   /* 8 */
        for (i = 0; i < 40; ++i)   /* nonsense: 10, 50, 10, 50 ... */
            CHECK(READ(i & 1 ? 50 : 10, 0) < 0x100);
        CHECK(g_lc == 1 && sc.temp_lc == 33);
        READ(12, 0);
        CHECK(READ(12, 0) == (12 | RTWN_TEMP_LC) && g_lc == 2 && sc.temp_iq == 36);   /* colder: both, but one after the other */
        n = g_iq;
        CHECK(READ(12, 0) == (12 | RTWN_TEMP_IQ) && g_lc == 2 && g_iq >= n + 4 && sc.temp_iq == 12);
        n = g_iq;
        for (i = 0; i < 4; ++i)
            CHECK(READ(18, 0) == 18 && g_lc == 2);   /* then 20 s without one again */
        CHECK(READ(18, 0) == (18 | RTWN_TEMP_LC) && g_lc == 3);
        READ(12, 1);
        CHECK(READ(12, 1) == (12 | RTWN_TEMP_LC) && g_lc == 4);
        CHECK(READ(0, 0) == 0 && sc.temp_lc == 12);   /* no reading */
        {   /* getting warmer fast: they take turns, neither is left out */
            int k, l0 = g_lc, order = 0;
            for (k = 0; k < 60; ++k) {
                r = READ(12 + k / 2, 0);
                CHECK((r & (RTWN_TEMP_LC | RTWN_TEMP_IQ)) != (RTWN_TEMP_LC | RTWN_TEMP_IQ));
                if (r & RTWN_TEMP_IQ)
                    order = order * 10 + 2;
                else if (r & RTWN_TEMP_LC)
                    order = order * 10 + 1;
            }
            CHECK(g_lc - l0 >= 3 && order / 1000 > 0 && abs(sc.temp_iq - sc.temp_lc) <= 12);
            printf("  getting warmer by 30 steps: LC and IQ in the order %d, at %d / %d in the end\n", order, sc.temp_lc,
                   sc.temp_iq);
            for (k = 0; k < 40; ++k)
                READ(12, 1);
            CHECK(sc.temp_lc == 12 && sc.temp_iq == 12);
        }
        CHECK(R[R92C_TXPAUSE] == 0 && (R[R92C_BCN_CTRL(0)] & R92C_BCN_CTRL_EN_BCN));   /* sending and beacons on again */
        for (i = 0x100, n = 0; i < 0x1000; ++i)
            n += R[i] != was[i] && !(i >= 0x820 && i < 0x900) && i < 0xc00;
        CHECK(n == 0);   /* nothing else changed */
    }
    /* the settings */
    CHECK(c->check(&sc, 1) == 0 && c->check(&sc, 0) == 0);
    {   /* the gain: only its seven bits, and the look at the settings leaves it so */
        const uint32_t was = r4(R92C_OFDM0_AGCCORE1(0));
        CHECK(was == 0x69553420 && (was & 0x7f) == RTWN_GAIN_START);
        c->gain(&sc, 0x38);
        CHECK(r4(R92C_OFDM0_AGCCORE1(0)) == 0x69553438 && c->check(&sc, 0) == 0);
        CHECK(r4(R92C_OFDM0_AGCCORE1(0)) == 0x69553438);
        c->gain(&sc, RTWN_GAIN_START);
        CHECK(r4(R92C_OFDM0_AGCCORE1(0)) == was && c->check(&sc, 0) == 0);
    }
    R[R92C_RXDMA_AGG_PG_TH] = 1;
    CHECK(c->check(&sc, 0) == 1 && R[R92C_RXDMA_AGG_PG_TH] == 48 && c->check(&sc, 0) == 0);
    for (i = 0; i < 2; ++i) {
        R[R92C_RXDMA_AGG_PG_TH] = 1;
        CHECK(c->check(&sc, 0) == 1);
    }
    R[R92C_RXDMA_AGG_PG_TH] = 1;   /* the fourth time: left alone */
    CHECK(c->check(&sc, 0) == 0 && R[R92C_RXDMA_AGG_PG_TH] == 1);
    R[R92C_RXDMA_AGG_PG_TH] = 48;
    CHECK(c->check(&sc, 1) == 0);
    R[R92C_RL] = 9;   /* different at the first look after the start: it changes by itself, left alone from then on */
    CHECK(c->check(&sc, 0) == 0 && R[R92C_RL] == 9);
    R[R92C_RL] = 11;
    CHECK(c->check(&sc, 0) == 0 && R[R92C_RL] == 11);
    R[R92C_RL] = 0x30;
    w4(R92C_TXDMA_STATUS, 0x20);   /* only cleared (the model keeps what is written) */
    CHECK(c->check(&sc, 0) == 0);
    w4(R92C_TXDMA_STATUS, 0);
    CHECK(c->check(&sc, 1) == 0 && c->check(&sc, 0) == 0);
    {   /* off and on again: every register as after the first start */
        static uint8_t was[sizeof(R)];
        memcpy(was, R, sizeof(R));
        memset(R + 0x100, 0, 0x900);   /* the chip was reset */
        CHECK(c->check(&sc, 0) == -1);
        g_no_drain = 1;   /* its sending hangs: switched off all the same */
        c->stop(&sc);
        g_no_drain = 0;
        CHECK(R[R92C_RF_CTRL] == 0 && !(R[R92C_MCUFWDL] & R92C_MCUFWDL_RDY));
        memset(R + 0x100, 0, 0xd00);
        memset(RF, 0, sizeof(RF));
        g_beacon_ok = 1;
        CHECK(c->init(&sc, &ch) == 0 && c->run_ap(&sc, MAC, 100) == 0);
        c->media_status(&sc, 2, 1);
        CHECK(c->check(&sc, 1) == 0 && c->check(&sc, 0) == 0);
        for (i = 0x100, n = 0; i < 0xe00; ++i)
            n += R[i] != was[i] && !(i >= 0x1cc && i < 0x220) && !(i >= 0x4f0 && i < 0x500) && !(i >= 0x820 && i < 0x900);
        CHECK(n == 0);
        CHECK((RF[R92C_RF_CHNLBW] & 0x3ff) == 6 && sc.temp_lc == 0);
    }
    c->media_status(&sc, 2, 0);
    CHECK(r4(R88E_MACID_NO_LINK) == 0xfffffffcu);
    c->stop(&sc);
    CHECK(!(R[R92C_MCUFWDL] & R92C_MCUFWDL_RDY) && R[R92C_RF_CTRL] == 0 && !(R[R92C_SYS_FUNC_EN + 1] & 4));
    free(sc.sc_priv);
    printf("%d checks, %d failed; %d ms of waiting in all\n", g_checks, g_bad, g_spin_us / 1000);
    return g_bad != 0;
}
