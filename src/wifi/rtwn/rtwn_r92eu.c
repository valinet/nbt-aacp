/*-
 * nbt_wifi: RTL8192EU on USB (TP-Link TL-WN823N v2/v3, 2357:0109), ported from FreeBSD sys/dev/rtwn/rtl8192e/.
 *
 * Copyright (c) 2010 Damien Bergamini <damien.bergamini@free.fr>
 * Copyright (c) 2014 Kevin Lo <kevlo@FreeBSD.org>
 * Copyright (c) 2015-2017 Andriy Voskoboinyk <avos@FreeBSD.org>
 * Copyright (c) 2017 Kevin Lo <kevlo@FreeBSD.org>
 * Copyright (C) 2026 Valentin Radu (port pattern for nbt_wifi)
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
 */

#include <stdlib.h>
#include "rtwn_port.h"
#include "r92e.h"
#include "r92e_reg.h"
#include "r92e_priv.h"
#include "r92e_var.h"
#include "r92e_rom_image.h"
#include "r92eu.h"
#include "r92eu_reg.h"

/* ---- r92e_rf.c ---- */

static uint32_t
r92e_rf_read(struct rtwn_softc *sc, int chain, uint8_t addr)
{
	uint32_t val;

	val = rtwn_bb_read(sc, R92C_HSSI_PARAM2(chain));
	rtwn_bb_write(sc, R92C_HSSI_PARAM2(chain),
	    RW(val, R92C_HSSI_PARAM2_READ_ADDR, addr) &
	    ~R92C_HSSI_PARAM2_READ_EDGE);

	rtwn_delay(sc, 10);
	rtwn_bb_setbits(sc, R92C_HSSI_PARAM2(0), R92C_HSSI_PARAM2_READ_EDGE, 0);
	rtwn_delay(sc, 100);
	rtwn_bb_setbits(sc, R92C_HSSI_PARAM2(0), 0, R92C_HSSI_PARAM2_READ_EDGE);
	rtwn_delay(sc, 20);

	if (rtwn_bb_read(sc, R92C_HSSI_PARAM1(chain)) & R92C_HSSI_PARAM1_PI)
		val = rtwn_bb_read(sc, R92C_HSPI_READBACK(chain));
	else
		val = rtwn_bb_read(sc, R92C_LSSI_READBACK(chain));
	return (MS(val, R92C_LSSI_READBACK_DATA));
}

static void
r92e_rf_write(struct rtwn_softc *sc, int chain, uint8_t addr, uint32_t val)
{
	rtwn_bb_setbits(sc, 0x818, 0x20000, 0);
	rtwn_bb_write(sc, R92C_LSSI_PARAM(chain),
	    SM(R88E_LSSI_PARAM_ADDR, addr) | SM(R92C_LSSI_PARAM_DATA, val));
	rtwn_delay(sc, 1);
	rtwn_bb_setbits(sc, 0x818, 0, 0x20000);
}

/* ---- r92e_fw.c ---- */

static void
r92e_fw_reset(struct rtwn_softc *sc, int reason)
{
	(void)reason;

	/* Reset MCU IO wrapper. */
	rtwn_setbits_1(sc, R92C_RSV_CTRL + 1, 0x01, 0);
	rtwn_setbits_1_shift(sc, R92C_SYS_FUNC_EN,
	    R92C_SYS_FUNC_EN_CPUEN, 0, 1);

	/* Enable MCU IO wrapper. */
	rtwn_setbits_1(sc, R92C_RSV_CTRL + 1, 0, 0x01);
	rtwn_setbits_1_shift(sc, R92C_SYS_FUNC_EN,
	    0, R92C_SYS_FUNC_EN_CPUEN, 1);
}

static void
r92e_set_media_status(struct rtwn_softc *sc, int macid)
{
	struct r88e_fw_cmd_msrrpt status;

	if (macid & RTWN_MACID_VALID)
		status.msrb0 = R88E_MSRRPT_B0_ASSOC;
	else
		status.msrb0 = R88E_MSRRPT_B0_DISASSOC;
	status.macid = (uint8_t)(macid & ~RTWN_MACID_VALID);

	if (r88e_fw_cmd(sc, R88E_CMD_MSR_RPT, &status, sizeof(status)) != 0)
		device_printf(sc->sc_dev, "%s: cannot change media status!\n",
		    __func__);
}

/* ---- r92e_init.c ---- */

static int
r92e_llt_init(struct rtwn_softc *sc)
{
	int ntries, error;

	error = rtwn_setbits_4(sc, R92C_AUTO_LLT, 0, R92C_AUTO_LLT_INIT);
	if (error != 0)
		return (error);
	for (ntries = 0; ntries < 1000; ntries++) {
		if (!(rtwn_read_4(sc, R92C_AUTO_LLT) & R92C_AUTO_LLT_INIT))
			return (0);
		rtwn_delay(sc, 1);
	}
	return (ETIMEDOUT);
}

static void
r92e_crystalcap_write(struct rtwn_softc *sc)
{
	struct r92e_softc *rs = sc->sc_priv;
	uint32_t reg;
	uint8_t val;

	val = rs->crystalcap & 0x3f;
	reg = rtwn_bb_read(sc, R92E_AFE_XTAL_CTRL);
	rtwn_bb_write(sc, R92E_AFE_XTAL_CTRL,
	    RW(reg, R92E_AFE_XTAL_CTRL_ADDR, val | (uint32_t)val << 6));
	rtwn_bb_write(sc, R92C_AFE_XTAL_CTRL, 0x000f81fb);
}

static void
r92e_init_bb(struct rtwn_softc *sc)
{
	int i, j;

	rtwn_setbits_2(sc, R92C_SYS_FUNC_EN, 0,
	    R92C_SYS_FUNC_EN_USBA | R92C_SYS_FUNC_EN_USBD);

	/* Enable BB and RF. */
	rtwn_setbits_2(sc, R92C_SYS_FUNC_EN, 0,
	    R92C_SYS_FUNC_EN_BBRSTB | R92C_SYS_FUNC_EN_BB_GLB_RST |
	    R92C_SYS_FUNC_EN_DIO_RF);

	/* PathA RF Power On. */
	rtwn_write_1(sc, R92C_RF_CTRL,
	    R92C_RF_CTRL_EN | R92C_RF_CTRL_RSTB | R92C_RF_CTRL_SDMRSTB);

	/* Write BB initialization values. */
	for (i = 0; i < sc->bb_size; i++) {
		const struct rtwn_bb_prog *bb_prog = &sc->bb_prog[i];

		while (bb_prog->cond[0] != 0)
			bb_prog = bb_prog->next;

		for (j = 0; j < bb_prog->count; j++) {
			rtwn_bb_write(sc, bb_prog->reg[j], bb_prog->val[j]);
			rtwn_delay(sc, 1);
		}
	}

	/* Write AGC values. */
	for (i = 0; i < sc->agc_size; i++) {
		const struct rtwn_agc_prog *agc_prog = &sc->agc_prog[i];

		while (agc_prog->cond[0] != 0)
			agc_prog = agc_prog->next;

		for (j = 0; j < agc_prog->count; j++) {
			rtwn_bb_write(sc, R92C_OFDM0_AGCRSSITABLE,
			    agc_prog->val[j]);
			rtwn_delay(sc, 1);
		}
	}

	if (rtwn_bb_read(sc, R92C_HSSI_PARAM2(0)) & R92C_HSSI_PARAM2_CCK_HIPWR)
		sc->sc_flags |= RTWN_FLAG_CCK_HIPWR;

	rtwn_bb_write(sc, R92C_OFDM0_AGCCORE1(0), 0x00040022);
	rtwn_delay(sc, 1);
	rtwn_bb_write(sc, R92C_OFDM0_AGCCORE1(0), 0x00040020);
	rtwn_delay(sc, 1);

	r92e_crystalcap_write(sc);
}

static void
r92e_init_rf(struct rtwn_softc *sc)
{
	struct r92e_softc *rs = sc->sc_priv;
	uint32_t reg, type;
	int i, chain, idx, off;

	for (chain = 0, i = 0; chain < sc->nrxchains; chain++, i++) {
		/* Save RF_ENV control type. */
		idx = chain / 2;
		off = (chain % 2) * 16;
		reg = rtwn_bb_read(sc, R92C_FPGA0_RFIFACESW(idx));
		type = (reg >> off) & 0x10;

		/* Set RF_ENV enable. */
		rtwn_bb_setbits(sc, R92C_FPGA0_RFIFACEOE(chain), 0, 0x100000);
		rtwn_delay(sc, 1);
		/* Set RF_ENV output high. */
		rtwn_bb_setbits(sc, R92C_FPGA0_RFIFACEOE(chain), 0, 0x10);
		rtwn_delay(sc, 1);
		/* Set address and data lengths of RF registers. */
		rtwn_bb_setbits(sc, R92C_HSSI_PARAM2(chain),
		    R92C_HSSI_PARAM2_ADDR_LENGTH, 0);
		rtwn_delay(sc, 1);
		rtwn_bb_setbits(sc, R92C_HSSI_PARAM2(chain),
		    R92C_HSSI_PARAM2_DATA_LENGTH, 0);
		rtwn_delay(sc, 1);

		/* Write RF initialization values for this chain. */
		i += r92c_init_rf_chain(sc, &sc->rf_prog[i], chain);

		/* Restore RF_ENV control type. */
		reg = rtwn_bb_read(sc, R92C_FPGA0_RFIFACESW(idx));
		reg = (reg & ~(0x10u << off)) | (type << off);
		rtwn_bb_write(sc, R92C_FPGA0_RFIFACESW(idx), reg);

		/* Cache RF register CHNLBW. */
		rs->rf_chnlbw[chain] = rtwn_rf_read(sc, chain, R92C_RF_CHNLBW);
	}

	/* Turn CCK and OFDM blocks on. */
	rtwn_bb_setbits(sc, R92C_FPGA0_RFMOD, 0, R92C_RFMOD_CCK_EN);
	rtwn_bb_setbits(sc, R92C_FPGA0_RFMOD, 0, R92C_RFMOD_OFDM_EN);
}

static void
r92e_adj_crystal(struct rtwn_softc *sc)
{
	rtwn_setbits_1(sc, R92C_AFE_PLL_CTRL, R92C_AFE_PLL_CTRL_FREF_SEL, 0);
	rtwn_setbits_4(sc, R92E_APE_PLL_CTRL_EXT, 0x00000380, 0);
	rtwn_setbits_1(sc, R92C_AFE_PLL_CTRL, 0x40, 0);
	rtwn_setbits_4(sc, R92E_APE_PLL_CTRL_EXT, 0x00200000, 0);
}

static int
r92e_power_on(struct rtwn_softc *sc)
{
#define RTWN_CHK(res) do {	\
	if (res != 0)		\
		return (EIO);	\
} while (0)
	int ntries;

	if (rtwn_read_4(sc, R92C_SYS_CFG) & R92C_SYS_CFG_TRP_BT_EN)
		RTWN_CHK(rtwn_write_1(sc, R92C_LDO_SWR_CTRL, 0xc3));
	else {
		RTWN_CHK(rtwn_setbits_4(sc, R92E_LDOV12_CTRL, 0x00100000,
		    0x00500000));
		RTWN_CHK(rtwn_write_1(sc, R92C_LDO_SWR_CTRL, 0x83));
	}

	r92e_adj_crystal(sc);

	/* Enable WL suspend. */
	RTWN_CHK(rtwn_setbits_1_shift(sc, R92C_APS_FSMCO,
	    R92C_APS_FSMCO_AFSM_HSUS | R92C_APS_FSMCO_AFSM_PCIE, 0, 1));

	/* Disable HWPDN, SW LPS and WL suspend. */
	RTWN_CHK(rtwn_setbits_1_shift(sc, R92C_APS_FSMCO,
	    R92C_APS_FSMCO_APFM_RSM | R92C_APS_FSMCO_AFSM_HSUS |
	    R92C_APS_FSMCO_AFSM_PCIE | R92C_APS_FSMCO_APDM_HPDN, 0, 1));

	/* Wait for power ready bit. */
	for (ntries = 0; ntries < 5000; ntries++) {
		if (rtwn_read_4(sc, R92C_APS_FSMCO) & R92C_APS_FSMCO_SUS_HOST)
			break;
		rtwn_delay(sc, 10);
	}
	if (ntries == 5000) {
		device_printf(sc->sc_dev, "timeout waiting for chip power up\n");
		return (ETIMEDOUT);
	}

	/* Release WLON reset. */
	RTWN_CHK(rtwn_setbits_1_shift(sc, R92C_APS_FSMCO, 0,
	    R92C_APS_FSMCO_RDY_MACON, 2));

	RTWN_CHK(rtwn_setbits_1_shift(sc, R92C_APS_FSMCO, 0,
	    R92C_APS_FSMCO_APFM_ONMAC, 1));
	for (ntries = 0; ntries < 5000; ntries++) {
		if (!(rtwn_read_2(sc, R92C_APS_FSMCO) &
		    R92C_APS_FSMCO_APFM_ONMAC))
			break;
		rtwn_delay(sc, 10);
	}
	if (ntries == 5000)
		return (ETIMEDOUT);

	/* Enable MAC DMA/WMAC/SCHEDULE/SEC blocks. */
	RTWN_CHK(rtwn_write_2(sc, R92C_CR, 0));
	RTWN_CHK(rtwn_setbits_2(sc, R92C_CR, 0,
	    R92C_CR_HCI_TXDMA_EN | R92C_CR_TXDMA_EN |
	    R92C_CR_HCI_RXDMA_EN | R92C_CR_RXDMA_EN |
	    R92C_CR_PROTOCOL_EN | R92C_CR_SCHEDULE_EN |
	    ((sc->sc_hwcrypto != RTWN_CRYPTO_SW) ? R92C_CR_ENSEC : 0) |
	    R92C_CR_CALTMR_EN));

	return (0);
#undef RTWN_CHK
}

static void
r92e_power_off(struct rtwn_softc *sc)
{
	int error, ntries;

	/* Stop Rx. */
	error = rtwn_write_1(sc, R92C_CR, 0);
	if (error == ENXIO || sc->gone)
		return;

	/* Block all Tx queues. */
	rtwn_write_1(sc, R92C_TXPAUSE, R92C_TX_QUEUE_ALL);

	for (ntries = 0; ntries < 5000; ntries++) {
		if (rtwn_read_4(sc, R88E_SCH_TXCMD) == 0)
			break;
		rtwn_delay(sc, 10);
	}
	if (ntries == 5000) {
		device_printf(sc->sc_dev, "%s: failed to block Tx queues\n",
		    __func__);
		return;
	}

	/* CCK and OFDM are disabled, and clocks are gated. */
	rtwn_setbits_1(sc, R92C_SYS_FUNC_EN, R92C_SYS_FUNC_EN_BBRSTB, 0);
	rtwn_delay(sc, 1);

	/* Reset whole BB. */
	rtwn_setbits_1(sc, R92C_SYS_FUNC_EN, R92C_SYS_FUNC_EN_BB_GLB_RST, 0);

	/* Reset MAC TRX. */
	rtwn_write_1(sc, R92C_CR,
	    R92C_CR_HCI_TXDMA_EN | R92C_CR_HCI_RXDMA_EN);

	/* Check if removed later. */
	rtwn_setbits_1_shift(sc, R92C_CR, R92C_CR_ENSEC, 0, 1);

	/* Respond TxOK to scheduler. */
	rtwn_setbits_1(sc, R92C_DUAL_TSF_RST, 0, R92C_DUAL_TSF_RST_TXOK);

	/* Reset MCU. */
	rtwn_write_1(sc, R92C_MCUFWDL, 0);

	/* Reset MCU IO wrapper. */
	rtwn_setbits_1(sc, R92C_RSV_CTRL + 1, 0x01, 0);
	rtwn_setbits_1_shift(sc, R92C_SYS_FUNC_EN,
	    R92C_SYS_FUNC_EN_CPUEN, 0, 1);

	/* Enable MCU IO wrapper. */
	rtwn_setbits_1(sc, R92C_RSV_CTRL + 1, 0, 0x01);

	/* Turn off RF. */
	rtwn_write_1(sc, R92C_RF_CTRL, 0);

	/* Switch DPDT_SEL_P output. */
	rtwn_setbits_1(sc, R92C_LEDCFG2, 0x80, 0);

	/* Turn off MAC by HW state machine. */
	rtwn_setbits_1_shift(sc, R92C_APS_FSMCO, 0, R92C_APS_FSMCO_APFM_OFF, 1);

	for (ntries = 0; ntries < 5000; ntries++) {
		if ((rtwn_read_2(sc, R92C_APS_FSMCO) &
		    R92C_APS_FSMCO_APFM_OFF) == 0)
			break;
		rtwn_delay(sc, 10);
	}
	if (ntries == 5000) {
		device_printf(sc->sc_dev, "%s: could not turn off MAC\n",
		    __func__);
		return;
	}

	/* Enable WL suspend. */
	rtwn_setbits_1_shift(sc, R92C_APS_FSMCO, R92C_APS_FSMCO_AFSM_PCIE,
	    R92C_APS_FSMCO_AFSM_HSUS, 1);
}

/* ---- r92e_rom.c ---- */

static void
r92e_parse_rom(struct rtwn_softc *sc, uint8_t *buf)
{
	struct r92e_softc *rs = sc->sc_priv;
	struct r92e_rom *rom = (struct r92e_rom *)buf;
	uint8_t pwr_diff;
	int i, j, k;

	sc->thermal_meter = rom->thermal_meter;
	rs->crystalcap = RTWN_GET_ROM_VAR(rom->crystalcap,
	    R92E_ROM_CRYSTALCAP_DEF);

	for (i = 0; i < sc->ntxchains; i++) {
		struct r92e_tx_pwr_2g *pwr_2g = &rom->tx_pwr[i].pwr_2g;
		struct r92e_tx_pwr_diff_2g *pwr_diff_2g =
		    &rom->tx_pwr[i].pwr_diff_2g;

		for (j = 0; j < R92E_GROUP_2G - 1; j++) {
			rs->cck_tx_pwr[i][j] =
			    RTWN_GET_ROM_VAR(pwr_2g->cck[j],
			        R92E_DEF_TX_PWR_2G);
			rs->ht40_tx_pwr_2g[i][j] =
			    RTWN_GET_ROM_VAR(pwr_2g->ht40[j],
			        R92E_DEF_TX_PWR_2G);
		}
		rs->cck_tx_pwr[i][j] = RTWN_GET_ROM_VAR(pwr_2g->cck[j],
		    R92E_DEF_TX_PWR_2G);

		rs->cck_tx_pwr_diff_2g[i][0] = 0;
		rs->bw40_tx_pwr_diff_2g[i][0] = 0;
		pwr_diff = RTWN_GET_ROM_VAR(pwr_diff_2g->ht20_ofdm,
		    R92E_DEF_TX_PWR_HT20_DIFF);
		if (pwr_diff != R92E_DEF_TX_PWR_HT20_DIFF) {
			rs->ofdm_tx_pwr_diff_2g[i][0] = RTWN_SIGN4TO8(
			    MS(pwr_diff_2g->ht20_ofdm, LOW_PART));
			rs->bw20_tx_pwr_diff_2g[i][0] = RTWN_SIGN4TO8(
			    MS(pwr_diff_2g->ht20_ofdm, HIGH_PART));
		} else {
			rs->ofdm_tx_pwr_diff_2g[i][0] =
			rs->bw20_tx_pwr_diff_2g[i][0] = (int8_t)pwr_diff;
		}

		for (j = 1, k = 0; k < (int)nitems(pwr_diff_2g->diff123); j++, k++) {
			pwr_diff = RTWN_GET_ROM_VAR(
			    pwr_diff_2g->diff123[k].ofdm_cck,
			    R92E_DEF_TX_PWR_DIFF);
			if (pwr_diff != R92E_DEF_TX_PWR_DIFF) {
				rs->cck_tx_pwr_diff_2g[i][j] = RTWN_SIGN4TO8(
				    MS(pwr_diff_2g->diff123[k].ofdm_cck,
				    LOW_PART));
				rs->ofdm_tx_pwr_diff_2g[i][j] = RTWN_SIGN4TO8(
				    MS(pwr_diff_2g->diff123[k].ofdm_cck,
				    HIGH_PART));
			} else {
				rs->cck_tx_pwr_diff_2g[i][j] =
				rs->ofdm_tx_pwr_diff_2g[i][j] = (int8_t)pwr_diff;
			}
			pwr_diff = RTWN_GET_ROM_VAR(
			    pwr_diff_2g->diff123[k].ht40_ht20,
			    R92E_DEF_TX_PWR_DIFF);
			if (pwr_diff != R92E_DEF_TX_PWR_DIFF) {
				rs->bw20_tx_pwr_diff_2g[i][j] = RTWN_SIGN4TO8(
				    MS(pwr_diff_2g->diff123[k].ht40_ht20,
				    LOW_PART));
				rs->bw40_tx_pwr_diff_2g[i][j] = RTWN_SIGN4TO8(
				    MS(pwr_diff_2g->diff123[k].ht40_ht20,
				    HIGH_PART));
			} else {
				rs->bw20_tx_pwr_diff_2g[i][j] =
				rs->bw40_tx_pwr_diff_2g[i][j] = (int8_t)pwr_diff;
			}
		}
	}

	rs->regulatory = MS(rom->rf_board_opt, R92C_ROM_RF1_REGULATORY);

	/* Read MAC address. */
	IEEE80211_ADDR_COPY(sc->sc_ic.ic_macaddr, rom->macaddr);
}

/* ---- r92c_chan.c (r92c_write_txpower) + r92e_chan.c ---- */

static void
r92c_write_txpower(struct rtwn_softc *sc, int chain,
    uint8_t power[RTWN_RIDX_COUNT])
{
	uint32_t reg;

	/* Write per-CCK rate Tx power. */
	if (chain == 0) {
		reg = rtwn_bb_read(sc, R92C_TXAGC_A_CCK1_MCS32);
		reg = RW(reg, R92C_TXAGC_A_CCK1,  power[RTWN_RIDX_CCK1]);
		rtwn_bb_write(sc, R92C_TXAGC_A_CCK1_MCS32, reg);
		reg = rtwn_bb_read(sc, R92C_TXAGC_B_CCK11_A_CCK2_11);
		reg = RW(reg, R92C_TXAGC_A_CCK2,  power[RTWN_RIDX_CCK2]);
		reg = RW(reg, R92C_TXAGC_A_CCK55, power[RTWN_RIDX_CCK55]);
		reg = RW(reg, R92C_TXAGC_A_CCK11, power[RTWN_RIDX_CCK11]);
		rtwn_bb_write(sc, R92C_TXAGC_B_CCK11_A_CCK2_11, reg);
	} else {
		reg = rtwn_bb_read(sc, R92C_TXAGC_B_CCK1_55_MCS32);
		reg = RW(reg, R92C_TXAGC_B_CCK1,  power[RTWN_RIDX_CCK1]);
		reg = RW(reg, R92C_TXAGC_B_CCK2,  power[RTWN_RIDX_CCK2]);
		reg = RW(reg, R92C_TXAGC_B_CCK55, power[RTWN_RIDX_CCK55]);
		rtwn_bb_write(sc, R92C_TXAGC_B_CCK1_55_MCS32, reg);
		reg = rtwn_bb_read(sc, R92C_TXAGC_B_CCK11_A_CCK2_11);
		reg = RW(reg, R92C_TXAGC_B_CCK11, power[RTWN_RIDX_CCK11]);
		rtwn_bb_write(sc, R92C_TXAGC_B_CCK11_A_CCK2_11, reg);
	}
	/* Write per-OFDM rate Tx power. */
	rtwn_bb_write(sc, R92C_TXAGC_RATE18_06(chain),
	    SM(R92C_TXAGC_RATE06, power[RTWN_RIDX_OFDM6]) |
	    SM(R92C_TXAGC_RATE09, power[RTWN_RIDX_OFDM9]) |
	    SM(R92C_TXAGC_RATE12, power[RTWN_RIDX_OFDM12]) |
	    SM(R92C_TXAGC_RATE18, power[RTWN_RIDX_OFDM18]));
	rtwn_bb_write(sc, R92C_TXAGC_RATE54_24(chain),
	    SM(R92C_TXAGC_RATE24, power[RTWN_RIDX_OFDM24]) |
	    SM(R92C_TXAGC_RATE36, power[RTWN_RIDX_OFDM36]) |
	    SM(R92C_TXAGC_RATE48, power[RTWN_RIDX_OFDM48]) |
	    SM(R92C_TXAGC_RATE54, power[RTWN_RIDX_OFDM54]));
	/* Write per-MCS Tx power. */
	rtwn_bb_write(sc, R92C_TXAGC_MCS03_MCS00(chain),
	    SM(R92C_TXAGC_MCS00,  power[RTWN_RIDX_HT_MCS(0)]) |
	    SM(R92C_TXAGC_MCS01,  power[RTWN_RIDX_HT_MCS(1)]) |
	    SM(R92C_TXAGC_MCS02,  power[RTWN_RIDX_HT_MCS(2)]) |
	    SM(R92C_TXAGC_MCS03,  power[RTWN_RIDX_HT_MCS(3)]));
	rtwn_bb_write(sc, R92C_TXAGC_MCS07_MCS04(chain),
	    SM(R92C_TXAGC_MCS04,  power[RTWN_RIDX_HT_MCS(4)]) |
	    SM(R92C_TXAGC_MCS05,  power[RTWN_RIDX_HT_MCS(5)]) |
	    SM(R92C_TXAGC_MCS06,  power[RTWN_RIDX_HT_MCS(6)]) |
	    SM(R92C_TXAGC_MCS07,  power[RTWN_RIDX_HT_MCS(7)]));
	if (sc->ntxchains >= 2) {
		rtwn_bb_write(sc, R92C_TXAGC_MCS11_MCS08(chain),
		    SM(R92C_TXAGC_MCS08,  power[RTWN_RIDX_HT_MCS(8)]) |
		    SM(R92C_TXAGC_MCS09,  power[RTWN_RIDX_HT_MCS(9)]) |
		    SM(R92C_TXAGC_MCS10,  power[RTWN_RIDX_HT_MCS(10)]) |
		    SM(R92C_TXAGC_MCS11,  power[RTWN_RIDX_HT_MCS(11)]));
		rtwn_bb_write(sc, R92C_TXAGC_MCS15_MCS12(chain),
		    SM(R92C_TXAGC_MCS12,  power[RTWN_RIDX_HT_MCS(12)]) |
		    SM(R92C_TXAGC_MCS13,  power[RTWN_RIDX_HT_MCS(13)]) |
		    SM(R92C_TXAGC_MCS14,  power[RTWN_RIDX_HT_MCS(14)]) |
		    SM(R92C_TXAGC_MCS15,  power[RTWN_RIDX_HT_MCS(15)]));
	}
}

static int
r92e_get_power_group(struct rtwn_softc *sc, struct ieee80211_channel *c)
{
	uint8_t chan;
	(void)sc;

	chan = rtwn_chan2centieee(c);
	if (!IEEE80211_IS_CHAN_2GHZ(c))
		return (-1);
	if (chan <= 2)
		return (0);
	if (chan <= 5)
		return (1);
	if (chan <= 8)
		return (2);
	if (chan <= 11)
		return (3);
	if (chan <= 14)
		return (4);
	return (-1);
}

static void
r92e_get_txpower(struct rtwn_softc *sc, int chain, struct ieee80211_channel *c,
    uint8_t power[RTWN_RIDX_COUNT])
{
	struct r92e_softc *rs = sc->sc_priv;
	int i, ridx, group, max_mcs;
	int limit = sc->sc_ic.ic_txpowlimit;

	group = r92e_get_power_group(sc, c);
	if (group == -1)
		return;

	max_mcs = RTWN_RIDX_HT_MCS(sc->ntxchains * 8 - 1);

	for (ridx = RTWN_RIDX_CCK1; ridx <= RTWN_RIDX_CCK11; ridx++) {
		power[ridx] = (uint8_t)rs->cck_tx_pwr[chain][group];
		if (power[ridx] > limit)
			power[ridx] = (uint8_t)limit;
	}
	for (ridx = RTWN_RIDX_OFDM6; ridx <= max_mcs; ridx++) {
		power[ridx] = (uint8_t)rs->ht40_tx_pwr_2g[chain][group];
		if (power[ridx] > limit)
			power[ridx] = (uint8_t)limit;
	}

	for (ridx = RTWN_RIDX_OFDM6; ridx <= RTWN_RIDX_OFDM54; ridx++) {
		int pwr = (int)power[ridx] + rs->ofdm_tx_pwr_diff_2g[chain][0];
		power[ridx] = (uint8_t)(pwr < 0 ? 0 : pwr);
	}

	for (i = 0; i < sc->ntxchains; i++) {
		int min_mcs = RTWN_RIDX_HT_MCS(i * 8);
		int8_t pwr_diff = rs->bw20_tx_pwr_diff_2g[chain][i];

		for (ridx = min_mcs; ridx <= max_mcs; ridx++) {
			int pwr = (int)power[ridx] + pwr_diff;
			power[ridx] = (uint8_t)(pwr < 0 ? 0 : pwr);
		}
	}

	for (ridx = RTWN_RIDX_CCK1; ridx <= max_mcs; ridx++) {
		if (power[ridx] > R92C_MAX_TX_PWR)
			power[ridx] = R92C_MAX_TX_PWR;
	}
}

static void
r92e_set_txpower(struct rtwn_softc *sc, struct ieee80211_channel *c)
{
	uint8_t power[RTWN_RIDX_COUNT];
	int i;

	for (i = 0; i < sc->ntxchains; i++) {
		memset(power, 0, sizeof(power));
		r92e_get_txpower(sc, i, c, power);
		r92c_write_txpower(sc, i, power);
	}
}

static void
r92e_set_bw20(struct rtwn_softc *sc)
{
	int i;

	rtwn_setbits_2(sc, R92C_WMAC_TRXPTCL_CTL, 0x180, 0);
	rtwn_write_1(sc, R12A_DATA_SEC, R12A_DATA_SEC_NO_EXT);

	rtwn_bb_setbits(sc, R92C_FPGA0_RFMOD, R92C_RFMOD_40MHZ, 0);
	rtwn_bb_setbits(sc, R92C_FPGA1_RFMOD, R92C_RFMOD_40MHZ, 0);

	/* Select 20MHz bandwidth. */
	for (i = 0; i < sc->nrxchains; i++)
		rtwn_rf_setbits(sc, i, R92C_RF_CHNLBW,
		    R88E_RF_CHNLBW_BW20, 0xc00);

	rtwn_bb_setbits(sc, R92C_OFDM0_TXPSEUDONOISEWGT, 0xc0000000, 0);
}

static void
r92e_set_chan(struct rtwn_softc *sc, struct ieee80211_channel *c)
{
	struct r92e_softc *rs = sc->sc_priv;
	uint8_t chan = rtwn_chan2centieee(c);
	int i;

	for (i = 0; i < sc->nrxchains; i++) {
		rtwn_rf_write(sc, i, R92C_RF_CHNLBW,
		    RW(rs->rf_chnlbw[0], R92C_RF_CHNLBW_CHNL, chan));
	}

	r92e_set_bw20(sc);
	r92e_set_txpower(sc, c);
	rtwn_delay(sc, 10000);
}

/* ---- r92eu_init.c ---- */

static void
r92eu_init_rx_agg(struct rtwn_softc *sc)
{
	struct r92e_softc *rs = sc->sc_priv;

	/* Rx aggregation (USB). */
	rtwn_setbits_1(sc, R12A_RXDMA_PRO, 0x20, 0x1e);
	rtwn_write_4(sc, R92C_RXDMA_AGG_PG_TH,
	    (uint32_t)(rs->ac_usb_dma_size | (rs->ac_usb_dma_time << 8)));
	rtwn_setbits_1(sc, R92C_TRXDMA_CTRL, 0,
	    R92C_TRXDMA_CTRL_RXDMA_AGG_EN);
}

static void
r92eu_post_init(struct rtwn_softc *sc)
{
	/* Setup RTS BW (equal to data BW). */
	rtwn_setbits_1(sc, R92C_QUEUE_CTRL, 0x08, 0);

	/* Reset USB mode switch setting. */
	rtwn_write_1(sc, R92C_ACLK_MON, 0);
	rtwn_write_1(sc, R92C_USB_HRPWM, 0);
}

/* ---- nbt_wifi entrypoints ---- */

void
rtwn_r92eu_media_status(struct rtwn_softc *sc, int macid, int connected)
{
	r92e_set_media_status(sc, macid | (connected ? 0x8000 : 0));
}

int
rtwn_r92eu_attach(struct rtwn_softc *sc)
{
	struct r92e_softc *rs;
	uint32_t reg;
	uint8_t *rom;
	int error;

	rs = calloc(1, sizeof(*rs));
	if (rs == NULL)
		return (ENOMEM);
	rs->ac_usb_dma_size		= 0x06;
	rs->ac_usb_dma_time		= 0x20;
	sc->sc_priv			= rs;

	sc->tx_agg_desc_num		= 3;
	sc->sc_flags			= RTWN_FLAG_EXT_HDR;
	sc->mac_prog			= &rtl8192eu_mac[0];
	sc->mac_size			= (int)nitems(rtl8192eu_mac);
	sc->bb_prog			= &rtl8192eu_bb[0];
	sc->bb_size			= (int)nitems(rtl8192eu_bb);
	sc->agc_prog			= &rtl8192eu_agc[0];
	sc->agc_size			= (int)nitems(rtl8192eu_agc);
	sc->rf_prog			= &rtl8192eu_rf[0];
	sc->fwname			= "rtwn-rtl8192eufw";
	sc->fwsig			= 0x92e;
	sc->fw_start_addr		= R92C_FW_START_ADDR;
	sc->page_count			= R92E_TX_PAGE_COUNT;
	sc->pktbuf_count		= 0;
	sc->ackto			= 0x40;
	sc->npubqpages			= R92E_PUBQ_NPAGES;
	sc->page_size			= R92E_TX_PAGE_SIZE;
	sc->txdesc_len			= sizeof(struct r12au_tx_desc);
	sc->efuse_maxlen		= R92E_EFUSE_MAX_LEN;
	sc->efuse_maplen		= R92E_EFUSE_MAP_LEN;
	sc->rx_dma_size			= R92E_RX_DMA_BUFFER_SIZE;
	sc->fwsize_limit		= R92E_MAX_FW_SIZE;
	sc->bcn_status_reg[0]		= R92C_TDECTRL;
	sc->bcn_status_reg[1]		= R21A_DWBCN1_CTRL;
	sc->rcr				= 0;
	sc->ntxchains			= 2;
	sc->nrxchains			= 2;
	sc->bcn_check_interval		= 100;
	sc->sc_hwcrypto			= RTWN_CRYPTO_SW;
	sc->sc_ic.ic_txpowlimit		= R92C_MAX_TX_PWR;
	sc->cur_bcnq_id			= RTWN_VAP_ID_INVALID;
	sc->nvaps = sc->ap_vaps = sc->bcn_vaps = 1;
	sc->mon_vaps = 0;

	sc->rf_read			= r92e_rf_read;
	sc->rf_write			= r92e_rf_write;
	sc->fw_reset			= r92e_fw_reset;
	sc->llt_init			= r92e_llt_init;
	sc->init_bcnq1_boundary		= NULL;

	reg = rtwn_read_4(sc, R92C_SYS_CFG);
	if (sc->gone)
		return (ENXIO);
	if (reg & R92C_SYS_CFG_TRP_VAUX_EN) {
		device_printf(sc->sc_dev, "test chip (SYS_CFG %08x): not supported\n", reg);
		return (EOPNOTSUPP);
	}

	rom = malloc(sc->efuse_maplen);
	if (rom == NULL)
		return (ENOMEM);
	error = rtwn_efuse_read_prepare(sc, rom, (uint16_t)sc->efuse_maplen);
	if (error == 0)
		r92e_parse_rom(sc, rom);
	free(rom);
	if (error != 0)
		return (error);

	rtwn_usb_setup_queues(sc);
	return (0);
}

int
rtwn_r92eu_init(struct rtwn_softc *sc, struct ieee80211_channel *c)
{
	int error;

	sc->sc_flags |= RTWN_STARTED;
	sc->sc_ic.ic_curchan = c;

	error = r92e_power_on(sc);
	if (error != 0) {
		device_printf(sc->sc_dev, "power on failed (%d)\n", error);
		return (error);
	}

	error = rtwn_load_firmware(sc);
	if (error == 0)
		sc->sc_flags |= RTWN_FW_LOADED;
	else
		return (error);

	sc->fwcur = 0;

	error = rtwn_mac_init(sc);
	if (error != 0) {
		device_printf(sc->sc_dev,
		    "%s: error while initializing MAC block\n", __func__);
		return (error);
	}

	error = rtwn_dma_init(sc);
	if (error != 0)
		return (error);

	rtwn_usb_drop_incorrect_tx(sc);

	rtwn_write_1(sc, R92C_RX_DRVINFO_SZ, R92C_RX_DRVINFO_SZ_DEF);
	r12a_init_intr(sc);

	rtwn_set_mode(sc, R92C_MSR_NOLINK, 0);
	rtwn_set_mode(sc, R92C_MSR_NOLINK, 1);
	error = rtwn_set_macaddr(sc, sc->sc_ic.ic_macaddr, 0);
	if (error != 0)
		return (error);

	rtwn_rxfilter_init(sc);

	rtwn_write_2(sc, R92C_RL,
	    SM(R92C_RL_SRL, 0x30) | SM(R92C_RL_LRL, 0x30));

	r12a_init_edca(sc);

	rtwn_setbits_1(sc, R92C_FWHW_TXQ_CTRL, 0,
	    R92C_FWHW_TXQ_CTRL_AMPDU_RTY_NEW);
	rtwn_write_1(sc, R92C_ACKTO, sc->ackto);

	r21au_init_tx_agg(sc);
	r92eu_init_rx_agg(sc);

	rtwn_init_beacon_reg(sc);

	rtwn_setbits_1(sc, R92C_CR, 0, R92C_CR_MACTXEN | R92C_CR_MACRXEN);

	r92e_init_bb(sc);
	r92e_init_rf(sc);
	r92e_set_chan(sc, c);

	rtwn_init_cam(sc);
	rtwn_init_seccfg(sc);

	rtwn_write_1(sc, R92C_HWSEQ_CTRL, R92C_TX_QUEUE_ALL);
	rtwn_write_4(sc, R92C_BAR_MODE_CTRL, 0x0201ffff);
	rtwn_write_1(sc, R92C_NAV_UPPER, 0);
	rtwn_setbits_1(sc, R92C_GPIO_MUXCFG, R92C_GPIO_MUXCFG_ENBT, 0);

	rtwn_mrr_init(sc);
	r92eu_post_init(sc);

	sc->sc_flags |= RTWN_RUNNING;
	return (sc->gone ? ENXIO : 0);
}

int
rtwn_r92eu_run_ap(struct rtwn_softc *sc, const uint8_t bssid[6], uint16_t intval)
{
	uint32_t basicrates;

	rtwn_set_mode(sc, R92C_MSR_AP, 0);
	rtwn_write_2(sc, R92C_BCN_PSR_RPT, 0xc000 | 0);
	rtwn_set_bssid(sc, bssid, 0);
	rtwn_write_2(sc, R92C_BCN_INTERVAL(0), intval);

	rtwn_write_2(sc, R92C_RXFLTMAP1,
	    1 << (IEEE80211_FC0_SUBTYPE_BAR >>
	    IEEE80211_FC0_SUBTYPE_SHIFT));
	rtwn_write_2(sc, R92C_RXFLTMAP2, 0xffff);
	rtwn_write_1(sc, R92C_TXPAUSE, 0);

	r92e_set_media_status(sc, 0 | 0x8000);

	rtwn_write_1(sc, R92C_DUAL_TSF_RST, R92C_DUAL_TSF_RESET(0));
	r92c_beacon_enable(sc, 0, 1);

	rtwn_set_ack_preamble(sc);

	basicrates = ((1 << RTWN_RIDX_CCK1) | (1 << RTWN_RIDX_CCK2) |
	    (1 << RTWN_RIDX_CCK55) | (1 << RTWN_RIDX_CCK11)) &
	    R92C_RRSR_RATE_MASK_2GHZ;
	rtwn_set_basicrates(sc, basicrates);
	rtwn_set_rts_rate(sc, basicrates);

	return (sc->gone ? ENXIO : 0);
}

int
rtwn_r92eu_beacon(struct rtwn_softc *sc, const uint8_t *frame, int len)
{
	uint8_t buf[RTWN_TX_DESC_SIZE + 512];
	struct rtwn_tx_desc_common *common = (struct rtwn_tx_desc_common *)buf;
	int ntries, error = 0;

	if (len > 512)
		return (EINVAL);
	memset(buf, 0, sc->txdesc_len);
	r12a_beacon_init(sc, buf, 0);
	r12a_beacon_set_rate(buf, 0);
	common->pktlen = htole16(len);
	common->offset = sc->txdesc_len;
	common->flags0 |= RTWN_FLAGS0_OWN;
	common->txdw7.usb_checksum = 0;
	{
		uint16_t sum = 0;
		int i;
		for (i = 0; i < 32 / 2; i++)
			sum ^= le16dec(buf + 2 * i);
		common->txdw7.usb_checksum = htole16(sum);
	}
	memcpy(buf + sc->txdesc_len, frame, len);

	rtwn_switch_bcnq(sc, 0);
	for (ntries = 0; ntries < 5; ntries++) {
		rtwn_reset_beacon_valid(sc, 0);
		error = rtwn_r21au_send(sc, 0, buf, sc->txdesc_len + len);
		if (error != 0)
			continue;
		error = rtwn_check_beacon_valid(sc, 0);
		if (error == 0)
			break;
	}
	if (ntries == 5) {
		device_printf(sc->sc_dev,
		    "%s: cannot push beacon into chip, error %d!\n",
		    __func__, error);
		return (error);
	}
	return (0);
}

void
rtwn_r92eu_beacon_enable(struct rtwn_softc *sc, int on)
{
	r92c_beacon_enable(sc, 0, on);
}

void
rtwn_r92eu_stop(struct rtwn_softc *sc)
{
	if (!(sc->sc_flags & RTWN_STARTED))
		return;
	sc->sc_flags &= ~(RTWN_STARTED | RTWN_RUNNING | RTWN_FW_LOADED);
	sc->fwver = 0;
	sc->cur_bcnq_id = RTWN_VAP_ID_INVALID;
	if (!sc->gone)
		r92e_power_off(sc);
}
