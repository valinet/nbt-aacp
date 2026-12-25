/*-
 * nbt_wifi: the RTL8188EU's / RTL8188EUS' register programming, ported from FreeBSD's rtwn(4) driver (sys/dev/rtwn:
 * if_rtwn*.c, rtl8192c/, rtl8188e/, usb/) the same way as the RTL8821AU's in rtwn_r21au.c: FreeBSD's functions are kept
 * as they are, apart from the lines marked "nbt_wifi", with the driver's methods (r88eu_attach) as direct calls; the
 * glue at the end (rtwn_r88eu_*) is new. Everything is static: the two ports share function names.
 *
 * The chip: 2.4 GHz only, 802.11n 1x1, one hostap vap, software crypto, a 20 MHz channel.
 * Tested on a PC (2026-12-22, Windows, libusb, a Mercusys MW150US v2, 2c4e:0102, chip cut D): an iPhone joined, 8 Mbit/s
 * each way at once without loss, three starts in a row without unplugging. Once, right after Windows'
 * own driver had used the stick, the firmware did not start until the stick was unplugged and plugged in again.
 * In a car (an F31, wireless CarPlay) since 2026-12-22. What FreeBSD's driver does and the first port did not, or what a phone
 * half a metre from the stick needs, was added after its logs: the calibration again when the chip's temperature changes
 * (rtwn_calib_to(), every 2 s; without it sound and picture lagged a while after a cold start: rtwn_r88eu_temp()); reports on
 * the frames sent (rtwn_r88eu_tx_desc(), r88e_ratectl_tx_complete()); the receiver's gain (rtwn_r88eu_gain()). With these, on
 * 2026-12-25, 27 of 175700 frames never came in a drive of 18 minutes. The start again without unplugging, the look at the
 * settings (rtwn_r88eu_check()) and what the gain should be are nbt_wifi's.
 *
 * Source: FreeBSD freebsd-src main, commit c87fbaa73f684022d4b0f3cce09442ff9634bf1b (2026-12-14).
 *
 * Copyright (c) 2010 Damien Bergamini <damien.bergamini@free.fr>
 * Copyright (c) 2014 Kevin Lo <kevlo@FreeBSD.org>
 * Copyright (c) 2015-2016 Andriy Voskoboinyk <avos@FreeBSD.org>
 * Copyright (c) 2016 Andriy Voskoboinyk <avos@FreeBSD.org>
 * Copyright (C) 2026 Valentin Radu (the port of the shared parts and the glue, from rtwn_r21au.c)
 *
 * The parts from rtl8192c/ (r92c_*) and if_rtwn*.c are under this licence (ISC):
 *
 * Permission to use, copy, modify, and distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 *
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
 * WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
 * ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
 * WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
 * ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
 * OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 *
 * The other parts (rtl8188e/, usb/, the glue) under this one (BSD-2-Clause):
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
 * SPDX-License-Identifier: ISC AND BSD-2-Clause
 */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "rtwn_port.h"
#include "r88eu_reg.h"
#include "r88e_priv.h"
#include "r88e_rom_image.h"
#include "r88e_rx_desc.h"
#include "r88e_tx_desc.h"
#include "r88e_fw_cmd.h"
#include "r92cu_tx_desc.h"

/* rtl8192c/r92c.h, rtl8188e/r88e.h, rtl8188e/usb/r88eu.h: the constants (the headers also declare functions) */
#define R88EU_PUBQ_NPAGES	142
#define R88EU_TX_PAGE_COUNT	169
#define R88E_TXPKTBUF_COUNT	177
#define R88E_RX_DMA_BUFFER_SIZE	0x2400
#undef R92C_TX_PAGE_SIZE
#define R92C_TX_PAGE_SIZE	128
#undef R92C_MAX_FW_SIZE
#define R92C_MAX_FW_SIZE	0x4000
#define RTWN_MACID_VALID	0x8000	/* if_rtwnvar.h */
#define R88E_CALIB_THRESHOLD	4	/* rtl8188e/r88e.h */

/* the members of rtl8192c/r92c_var.h's softc this chip uses; sc_priv is the RTL8821AU's type in rtwn_port.h */
struct r92c_softc {
	uint8_t			chip;
#define R92C_CHIP_92C		0x01
#define R92C_CHIP_92C_1T2R	0x02
#define R92C_CHIP_UMC_A_CUT	0x04
	struct rtwn_r88e_txpwr	*rs_txpwr;
	uint8_t			board_type;
	uint8_t			regulatory;
	uint8_t			crystalcap;
	int			rf_read_delay[3];
	uint32_t		rf_chnlbw[R92C_MAX_CHAINS];
	struct rtwn_r88e_txpwr	txpwr;		/* nbt_wifi: r88eu_attach.c's static one */
	uint16_t		qos_seq;	/* nbt_wifi: the sequence numbers of TID 0 */
};
#define R92C_PRIV(sc)	((struct r92c_softc *)(void *)(sc)->sc_priv)

/* mw150test.c (a PC, -DR88EU_TEST): which way of starting the firmware to try, and the registers into its log */
#ifdef R88EU_TEST
extern int r88eu_flags;
void r88eu_trace(struct rtwn_softc *sc, const char *what);
#else
#define r88eu_flags		R88EU_CPU_FIRST
#define r88eu_trace(sc, what)	((void)0)
#endif
#define R88EU_CPU_FIRST		1	/* the 8051 on before the download (Linux, rtl8xxxu_download_firmware) */
#define R88EU_MCU_IO		2	/* its IO wrapper is reset with it (as r21a_fw_reset) */
#define R88EU_DMA_FIRST		4	/* the Tx pages and queues before the firmware (Linux) */

/* rtwn_port.h has the RTL8821AU's RF access; here only the functions below */
#undef rtwn_rf_read
#undef rtwn_rf_write

/* ---- if_rtwn_efuse.c, as rtwn_r21au.c has them ---- */

static int
rtwn_efuse_switch_power(struct rtwn_softc *sc)
{
	uint32_t reg;
	int error;

	error = rtwn_write_1(sc, R92C_EFUSE_ACCESS, R92C_EFUSE_ACCESS_ON);
	if (error != 0)
		return (error);

	reg = rtwn_read_2(sc, R92C_SYS_FUNC_EN);
	if (!(reg & R92C_SYS_FUNC_EN_ELDR)) {
		error = rtwn_write_2(sc, R92C_SYS_FUNC_EN,
		    reg | R92C_SYS_FUNC_EN_ELDR);
		if (error != 0)
			return (error);
	}
	reg = rtwn_read_2(sc, R92C_SYS_CLKR);
	if ((reg & (R92C_SYS_CLKR_LOADER_EN | R92C_SYS_CLKR_ANA8M)) !=
	    (R92C_SYS_CLKR_LOADER_EN | R92C_SYS_CLKR_ANA8M)) {
		error = rtwn_write_2(sc, R92C_SYS_CLKR,
		    reg | R92C_SYS_CLKR_LOADER_EN | R92C_SYS_CLKR_ANA8M);
		if (error != 0)
			return (error);
	}

	return (0);
}

static int
rtwn_efuse_read_next(struct rtwn_softc *sc, uint8_t *val)
{
	uint32_t reg;
	int ntries, error;

	if (sc->next_rom_addr >= sc->efuse_maxlen)
		return (EFAULT);

	reg = rtwn_read_4(sc, R92C_EFUSE_CTRL);
	reg = RW(reg, R92C_EFUSE_CTRL_ADDR, sc->next_rom_addr);
	reg &= ~R92C_EFUSE_CTRL_VALID;

	error = rtwn_write_4(sc, R92C_EFUSE_CTRL, reg);
	if (error != 0)
		return (error);
	/* Wait for read operation to complete. */
	for (ntries = 0; ntries < 100; ntries++) {
		reg = rtwn_read_4(sc, R92C_EFUSE_CTRL);
		if (reg & R92C_EFUSE_CTRL_VALID)
			break;
		rtwn_delay(sc, 10);
	}
	if (ntries == 100) {
		device_printf(sc->sc_dev,
		    "could not read efuse byte at address 0x%x\n",
		    sc->next_rom_addr);
		return (ETIMEDOUT);
	}

	*val = MS(reg, R92C_EFUSE_CTRL_DATA);
	sc->next_rom_addr++;

	return (0);
}

static int
rtwn_efuse_read_data(struct rtwn_softc *sc, uint8_t *rom, uint8_t off,
    uint8_t msk)
{
	uint8_t reg;
	int addr, i, error;

	for (i = 0; i < 4; i++) {
		if (msk & (1 << i))
			continue;

		addr = off * 8 + i * 2;
		if (addr + 1 >= sc->efuse_maplen)
			return (EFAULT);

		error = rtwn_efuse_read_next(sc, &reg);
		if (error != 0)
			return (error);
		RTWN_DPRINTF(sc, RTWN_DEBUG_ROM, "rom[0x%03X] == 0x%02X\n",
		    addr, reg);
		rom[addr] = reg;

		error = rtwn_efuse_read_next(sc, &reg);
		if (error != 0)
			return (error);
		RTWN_DPRINTF(sc, RTWN_DEBUG_ROM, "rom[0x%03X] == 0x%02X\n",
		    addr + 1, reg);
		rom[addr + 1] = reg;
	}

	return (0);
}

static int
rtwn_efuse_read(struct rtwn_softc *sc, uint8_t *rom, uint16_t size)
{
#define RTWN_CHK(res) do {	\
	if ((error = res) != 0)	\
		goto end;	\
} while(0)
	uint8_t msk, off, reg;
	int error;

	/* Read full ROM image. */
	sc->next_rom_addr = 0;
	memset(rom, 0xff, size);

	RTWN_CHK(rtwn_efuse_read_next(sc, &reg));
	while (reg != 0xff) {
		/* check for extended header */
		if ((sc->sc_flags & RTWN_FLAG_EXT_HDR) &&
		    (reg & 0x1f) == 0x0f) {
			off = reg >> 5;
			RTWN_CHK(rtwn_efuse_read_next(sc, &reg));

			if ((reg & 0x0f) != 0x0f)
				off = ((reg & 0xf0) >> 1) | off;
			else
				continue;
		} else
			off = reg >> 4;
		msk = reg & 0xf;

		RTWN_CHK(rtwn_efuse_read_data(sc, rom, off, msk));
		RTWN_CHK(rtwn_efuse_read_next(sc, &reg));
	}

end:

#ifdef RTWN_DEBUG
	if (sc->sc_debug & RTWN_DEBUG_ROM)
		rtwn_dump_rom_contents(sc, rom, size);
#endif

	/* Device-specific: nbt_wifi: sc_efuse_postread is a no-op on the RTL8188EU */

	if (error != 0) {
		device_printf(sc->sc_dev, "%s: error while reading ROM\n",
		    __func__);
	}

	return (error);
#undef RTWN_CHK
}

static int
rtwn_efuse_read_prepare(struct rtwn_softc *sc, uint8_t *rom, uint16_t size)
{
	int error;

	/* nbt_wifi: sc_efuse_preread is a no-op on the RTL8188EU */

	error = rtwn_efuse_switch_power(sc);
	if (error != 0)
		goto fail;

	error = rtwn_efuse_read(sc, rom, size);

fail:
	rtwn_write_1(sc, R92C_EFUSE_ACCESS, R92C_EFUSE_ACCESS_OFF);

	return (error);
}

/* ---- rtl8188e/r88e_rom.c ---- */

static void
r88eu_set_macaddr(struct rtwn_softc *sc, uint8_t *buf)
{
	struct r88e_rom *rom = (struct r88e_rom *)buf;

	IEEE80211_ADDR_COPY(sc->sc_ic.ic_macaddr, rom->diff_d0.usb.macaddr);
}

static void
r88e_parse_rom(struct rtwn_softc *sc, uint8_t *buf)
{
	struct r92c_softc *rs = R92C_PRIV(sc);
	struct rtwn_r88e_txpwr *rt = rs->rs_txpwr;
	struct r88e_rom *rom = (struct r88e_rom *)buf;
	int i;

	rt->bw20_tx_pwr_diff = RTWN_SIGN4TO8(MS(rom->tx_pwr_diff, HIGH_PART));
	rt->ofdm_tx_pwr_diff = RTWN_SIGN4TO8(MS(rom->tx_pwr_diff, LOW_PART));
	for (i = 0; i < nitems(rom->cck_tx_pwr); i++)
		rt->cck_tx_pwr[i] = rom->cck_tx_pwr[i];
	for (i = 0; i < nitems(rom->ht40_tx_pwr); i++)
		rt->ht40_tx_pwr[i] = rom->ht40_tx_pwr[i];

	rs->crystalcap = RTWN_GET_ROM_VAR(rom->crystalcap,
	    R88E_ROM_CRYSTALCAP_DEF);
	rs->regulatory = MS(rom->rf_board_opt, R92C_ROM_RF1_REGULATORY);
	rs->board_type =
	    MS(RTWN_GET_ROM_VAR(rom->rf_board_opt, R92C_BOARD_TYPE_DONGLE),
		R92C_ROM_RF1_BOARD_TYPE);
	RTWN_DPRINTF(sc, RTWN_DEBUG_ROM, "%s: regulatory type %d\n",
	    __func__,rs->regulatory);

	sc->thermal_meter = rom->thermal_meter;

	r88eu_set_macaddr(sc, buf);
}

static int
rtwn_read_rom(struct rtwn_softc *sc)
{
	uint8_t *rom;
	int error;

	rom = malloc(sc->efuse_maplen);
	if (rom == NULL)
		return (ENOMEM);

	/* Read full ROM image. */
	RTWN_LOCK(sc);
	error = rtwn_efuse_read_prepare(sc, rom, sc->efuse_maplen);
	RTWN_UNLOCK(sc);
	if (error != 0)
		goto fail;

	/* Parse & save data in softc. */
	r88e_parse_rom(sc, rom);

fail:
	free(rom);

	return (error);
}

/* ---- rtl8188e/r88e_fw.c, if_rtwn_fw.c ---- */

static int
r88e_fw_cmd(struct rtwn_softc *sc, uint8_t id, const void *buf, int len)
{
	struct r88e_fw_cmd cmd;
	int ntries, error;

	if (!(sc->sc_flags & RTWN_FW_LOADED)) {
		RTWN_DPRINTF(sc, RTWN_DEBUG_FIRMWARE, "%s: firmware "
		    "was not loaded; command (id %d) will be discarded\n",
		    __func__, id);
		return (0);
	}

	/* Wait for current FW box to be empty. */
	for (ntries = 0; ntries < 100; ntries++) {
		if (!(rtwn_read_1(sc, R92C_HMETFR) & (1 << sc->fwcur)))
			break;
		rtwn_delay(sc, 2000);
	}
	if (ntries == 100) {
		device_printf(sc->sc_dev,
		    "could not send firmware command\n");
		return (ETIMEDOUT);
	}
	memset(&cmd, 0, sizeof(cmd));
	cmd.id = id;
	KASSERT(len <= sizeof(cmd.msg),
	    ("%s: firmware command too long (%d > %zu)\n",
	    __func__, len, sizeof(cmd.msg)));
	memcpy(cmd.msg, buf, len);

	/* Write the first word last since that will trigger the FW. */
	if (len > 3) {
		error = rtwn_write_4(sc, R88E_HMEBOX_EXT(sc->fwcur),
		    le32dec((uint8_t *)&cmd + 4));	/* nbt_wifi: no uint32_t access (gcc 4.4, strict aliasing) */
		if (error != 0)
			return (error);
	}
	error = rtwn_write_4(sc, R92C_HMEBOX(sc->fwcur), le32dec(&cmd));
	if (error != 0)
		return (error);

	sc->fwcur = (sc->fwcur + 1) % R92C_H2C_NBOX;

	return (0);
}

static void
r88e_fw_reset(struct rtwn_softc *sc, int reason)
{
	uint16_t reg;

	if (r88eu_flags & R88EU_MCU_IO)
		rtwn_setbits_1(sc, R92C_RSV_CTRL + 1, 0x08, 0);
	reg = rtwn_read_2(sc, R92C_SYS_FUNC_EN);
	rtwn_write_2(sc, R92C_SYS_FUNC_EN, reg & ~R92C_SYS_FUNC_EN_CPUEN);
	if (r88eu_flags & R88EU_MCU_IO)
		rtwn_setbits_1(sc, R92C_RSV_CTRL + 1, 0, 0x08);

	if (reason != RTWN_FW_RESET_SHUTDOWN) {
		rtwn_write_2(sc, R92C_SYS_FUNC_EN,
		    reg | R92C_SYS_FUNC_EN_CPUEN);
	}
}

static void
r88e_fw_download_enable(struct rtwn_softc *sc, int enable)
{
	if (enable) {
		/* nbt_wifi: 8051 enable, as r92c_fw_download_enable() and Linux have it (rtl8188e/ does not) */
		if (r88eu_flags & R88EU_CPU_FIRST)
			rtwn_setbits_1_shift(sc, R92C_SYS_FUNC_EN, 0,
			    R92C_SYS_FUNC_EN_CPUEN, 1);
		/* MCU firmware download enable. */
		rtwn_setbits_1(sc, R92C_MCUFWDL, 0, R92C_MCUFWDL_EN);
		/* 8051 reset. */
		rtwn_setbits_1_shift(sc, R92C_MCUFWDL, R92C_MCUFWDL_ROM_DLEN,
		    0, 2);
	} else {
		/* MCU download disable. */
		rtwn_setbits_1(sc, R92C_MCUFWDL, R92C_MCUFWDL_EN, 0);
		/* Reserved for f/w extension. */
		rtwn_write_1(sc, R92C_MCUFWDL + 1, 0);
	}
}

static void
r88e_macid_enable_link(struct rtwn_softc *sc, int id, int enable)
{
	uint32_t reg;

	reg = R88E_MACID_NO_LINK;
	if (id > 32)
		reg += 4;

	if (enable)
		rtwn_setbits_4(sc, reg, 1 << (id % 32), 0);
	else
		rtwn_setbits_4(sc, reg, 0, 1 << (id % 32));

	/* XXX max macid for tx reports */
}

static void
r88e_set_media_status(struct rtwn_softc *sc, int macid)
{
	struct r88e_fw_cmd_msrrpt status;

	if (macid & RTWN_MACID_VALID)
		status.msrb0 = R88E_MSRRPT_B0_ASSOC;
	else
		status.msrb0 = R88E_MSRRPT_B0_DISASSOC;
	status.macid = (macid & ~RTWN_MACID_VALID);

	r88e_macid_enable_link(sc, status.macid,
	    (macid & RTWN_MACID_VALID) != 0);

	if (r88e_fw_cmd(sc, R88E_CMD_MSR_RPT, &status, sizeof(status)) != 0) {
		device_printf(sc->sc_dev, "%s: cannot change media status!\n",
		    __func__);
	}
}

static int
rtwn_fw_loadpage(struct rtwn_softc *sc, int page, const uint8_t *buf,
    int len)
{
	uint32_t reg;
	uint16_t off;
	int mlen, error;

	reg = rtwn_read_4(sc, R92C_MCUFWDL);
	reg = RW(reg, R92C_MCUFWDL_PAGE, page);
	rtwn_write_4(sc, R92C_MCUFWDL, reg);

	error = 0;
	off = sc->fw_start_addr;
	while (len > 0) {
		if (len > R92C_FW_MAX_BLOCK_SIZE)
			mlen = R92C_FW_MAX_BLOCK_SIZE;
		else if (len > 4)
			mlen = 4;
		else
			mlen = 1;
		/* nbt_wifi: rtwn_usb_fw_write_block */
		error = rtwn_usb_write_region_1(sc, off, (uint8_t *)(uintptr_t)buf,
		    mlen);
		if (error != 0)
			break;
		off += mlen;
		buf += mlen;
		len -= mlen;
	}

	if (error != 0) {
		RTWN_DPRINTF(sc, RTWN_DEBUG_FIRMWARE,
		    "%s: could not load firmware page %d (offset %u)\n",
		    __func__, page, off);
	}

	return (error);
}

static int
rtwn_fw_checksum_report(struct rtwn_softc *sc)
{
	int ntries;

	for (ntries = 0; ntries < 25; ntries++) {
		if (rtwn_read_4(sc, R92C_MCUFWDL) & R92C_MCUFWDL_CHKSUM_RPT)
			break;
		rtwn_delay(sc, 10000);
	}
	if (ntries == 25) {
		RTWN_DPRINTF(sc, RTWN_DEBUG_FIRMWARE,
		    "timeout waiting for checksum report\n");
		return (ETIMEDOUT);
	}

	return (0);
}

static int
r88e_load_firmware(struct rtwn_softc *sc)
{
	const struct r92c_fw_hdr *hdr;
	const u_char *ptr;
	size_t len;
	int ntries, error;

	/* nbt_wifi: the image nbt_wifi read (and checked) from the firmware folder */
	if (sc->fw_data == NULL) {
		device_printf(sc->sc_dev,
		    "failed loadfirmware of file %s\n", sc->fwname);
		return (ENOENT);
	}

	len = sc->fw_size;
	if (len < sizeof(*hdr) || len > sc->fwsize_limit) {
		device_printf(sc->sc_dev, "wrong firmware size (%zu)\n", len);
		error = EINVAL;
		goto fail;
	}
	ptr = sc->fw_data;
	hdr = (const struct r92c_fw_hdr *)ptr;
	/* Check if there is a valid FW header and skip it. */
	if ((le16toh(hdr->signature) >> 4) == sc->fwsig) {
		sc->fwver = le16toh(hdr->version);

		RTWN_DPRINTF(sc, RTWN_DEBUG_FIRMWARE,
		    "FW (%s) V%u.%u %02u-%02u %02u:%02u\n",
		    sc->fwname,
		    le16toh(hdr->version), le16toh(hdr->subversion),
		    hdr->month, hdr->date, hdr->hour, hdr->minute);
		ptr += sizeof(*hdr);
		len -= sizeof(*hdr);
	}

	if (rtwn_read_1(sc, R92C_MCUFWDL) & R92C_MCUFWDL_RAM_DL_SEL) {
		rtwn_write_1(sc, R92C_MCUFWDL, 0);
		r88e_fw_reset(sc, RTWN_FW_RESET_DOWNLOAD);
	}

	/* Enable firmware download. */
	r88e_fw_download_enable(sc, 1);
	r88eu_trace(sc, "download on");

	error = 0;	/* compiler warning */
	for (ntries = 0; ntries < 3; ntries++) {
		const u_char *curr_ptr = ptr;
		const int maxpages = len / R92C_FW_PAGE_SIZE;
		int page;

		/* Reset the FWDL checksum. */
		rtwn_setbits_1(sc, R92C_MCUFWDL, 0, R92C_MCUFWDL_CHKSUM_RPT);

		for (page = 0; page < maxpages; page++) {
			error = rtwn_fw_loadpage(sc, page, curr_ptr,
			    R92C_FW_PAGE_SIZE);
			if (error != 0)
				break;
			curr_ptr += R92C_FW_PAGE_SIZE;
		}
		if (page != maxpages)
			continue;

		if (len % R92C_FW_PAGE_SIZE != 0) {
			error = rtwn_fw_loadpage(sc, page, curr_ptr,
			    len % R92C_FW_PAGE_SIZE);
			if (error != 0)
				continue;
		}

		/* Wait for checksum report. */
		error = rtwn_fw_checksum_report(sc);
		if (error == 0)
			break;
	}
	if (ntries == 3) {
		device_printf(sc->sc_dev,
		    "%s: failed to upload firmware %s (error %d)\n",
		    __func__, sc->fwname, error);
		goto fail;
	}

	r88eu_trace(sc, "downloaded");
	/* Disable firmware download. */
	r88e_fw_download_enable(sc, 0);

	rtwn_setbits_4(sc, R92C_MCUFWDL, R92C_MCUFWDL_WINTINI_RDY,
	    R92C_MCUFWDL_RDY);

	r88e_fw_reset(sc, RTWN_FW_RESET_CHECKSUM);
	r88eu_trace(sc, "8051 started");

	/* Wait for firmware readiness. */
	for (ntries = 0; ntries < 50; ntries++) {
		if (rtwn_read_4(sc, R92C_MCUFWDL) & R92C_MCUFWDL_WINTINI_RDY)
			break;
		rtwn_delay(sc, 10000);
	}
	r88eu_trace(sc, ntries == 50 ? "not ready" : "ready");
	if (ntries == 50) {
		device_printf(sc->sc_dev,
		    "timeout waiting for firmware readiness\n");
		error = ETIMEDOUT;
		goto fail;
	}

	error = 0;	/* nbt_wifi: sc_fw_write_finish is a no-op on the RTL8188EU */
fail:
	return (error);
}

/* ---- rtl8192c/r92c_rf.c, rtl8188e/r88e_rf.c ---- */

static uint32_t
r92c_rf_read(struct rtwn_softc *sc, int chain, uint8_t addr)
{
	struct r92c_softc *rs = R92C_PRIV(sc);
	uint32_t reg[R92C_MAX_CHAINS], val;

	reg[0] = rtwn_bb_read(sc, R92C_HSSI_PARAM2(0));
	if (chain != 0)
		reg[chain] = rtwn_bb_read(sc, R92C_HSSI_PARAM2(chain));

	rtwn_bb_write(sc, R92C_HSSI_PARAM2(0),
	    reg[0] & ~R92C_HSSI_PARAM2_READ_EDGE);
	rtwn_delay(sc, rs->rf_read_delay[0]);

	rtwn_bb_write(sc, R92C_HSSI_PARAM2(chain),
	    RW(reg[chain], R92C_HSSI_PARAM2_READ_ADDR, addr) |
	    R92C_HSSI_PARAM2_READ_EDGE);
	rtwn_delay(sc, rs->rf_read_delay[1]);

	rtwn_bb_write(sc, R92C_HSSI_PARAM2(0),
	    reg[0] | R92C_HSSI_PARAM2_READ_EDGE);
	rtwn_delay(sc, rs->rf_read_delay[2]);

	if (rtwn_bb_read(sc, R92C_HSSI_PARAM1(chain)) & R92C_HSSI_PARAM1_PI)
		val = rtwn_bb_read(sc, R92C_HSPI_READBACK(chain));
	else
		val = rtwn_bb_read(sc, R92C_LSSI_READBACK(chain));
	return (MS(val, R92C_LSSI_READBACK_DATA));
}

static void
r88e_rf_write(struct rtwn_softc *sc, int chain, uint8_t addr, uint32_t val)
{
	rtwn_bb_write(sc, R92C_LSSI_PARAM(chain),
	    SM(R88E_LSSI_PARAM_ADDR, addr) |
	    SM(R92C_LSSI_PARAM_DATA, val));
}

static void
r88e_rf_setbits(struct rtwn_softc *sc, int chain, uint8_t addr,
    uint32_t clr, uint32_t set)
{
	r88e_rf_write(sc, chain, addr,
	    (r92c_rf_read(sc, chain, addr) & ~clr) | set);
}

/* ---- rtl8188e/r88e_calib.c, rtl8192c/r92c_calib.c ---- */

struct r88e_iq_cal_reg_vals {
	uint32_t	adda[16];
	uint8_t		txpause;
	uint8_t		bcn_ctrl[2];
	uint32_t	gpio_muxcfg;
	uint32_t	cck0_afesetting;
	uint32_t	ofdm0_trxpathena;
	uint32_t	ofdm0_trmuxpar;
	uint32_t	fpga0_rfifacesw0;
	uint32_t	fpga0_rfifacesw1;
	uint32_t	fpga0_rfifaceoe0;
	uint32_t	fpga0_rfifaceoe1;
	uint32_t	config_ant0;
	uint32_t	config_ant1;
};

static int
r88e_iq_calib_chain(struct rtwn_softc *sc, uint16_t tx[2], uint16_t rx[2])
{
	uint32_t status;

	/* Set Rx IQ calibration mode table. */
	rtwn_bb_write(sc, R92C_FPGA0_IQK, 0);
	r88e_rf_write(sc, 0, R88E_RF_WE_LUT, 0x800a0);
	r88e_rf_write(sc, 0, R92C_RF_RCK_OS, 0x30000);
	r88e_rf_write(sc, 0, R92C_RF_TXPA_G(0), 0xf);
	r88e_rf_write(sc, 0, R92C_RF_TXPA_G(1), 0xf117b);
	rtwn_bb_write(sc, R92C_FPGA0_IQK, 0x80800000);

	/* IQ calibration settings. */
	rtwn_bb_write(sc, R92C_TX_IQK, 0x01007c00);
	rtwn_bb_write(sc, R92C_RX_IQK, 0x81004800);

	/* IQ calibration settings for chain 0. */
	rtwn_bb_write(sc, R92C_TX_IQK_TONE(0), 0x10008c1c);
	rtwn_bb_write(sc, R92C_RX_IQK_TONE(0), 0x30008c1c);
	rtwn_bb_write(sc, R92C_TX_IQK_PI(0), 0x82160804);
	rtwn_bb_write(sc, R92C_RX_IQK_PI(0), 0x28160000);

	/* LO calibration settings. */
	rtwn_bb_write(sc, R92C_IQK_AGC_RSP, 0x0046a911);

	/* We're doing LO and IQ calibration in one shot. */
	rtwn_bb_write(sc, R92C_IQK_AGC_PTS, 0xf9000000);
	rtwn_bb_write(sc, R92C_IQK_AGC_PTS, 0xf8000000);

	/* Give LO and IQ calibrations the time to complete. */
	rtwn_delay(sc, 10000);

	/* Read IQ calibration status. */
	status = rtwn_bb_read(sc, R92C_RX_POWER_IQK_AFTER(0));
	if (status & (1 << 28))
		return (0);	/* Tx failed. */

	/* Read Tx IQ calibration results. */
	tx[0] = MS(rtwn_bb_read(sc, R92C_TX_POWER_IQK_BEFORE(0)),
	    R92C_POWER_IQK_RESULT);
	tx[1] = MS(rtwn_bb_read(sc, R92C_TX_POWER_IQK_AFTER(0)),
	    R92C_POWER_IQK_RESULT);
	if (tx[0] == 0x142 || tx[1] == 0x042)
		return (0);	/* Tx failed. */

	rtwn_bb_write(sc, R92C_TX_IQK, 0x80007c00 | (tx[0] << 16) | tx[1]);

	/* Set Rx IQ calibration mode table. */
	rtwn_bb_write(sc, R92C_FPGA0_IQK, 0);
	r88e_rf_write(sc, 0, R88E_RF_WE_LUT, 0x800a0);
	r88e_rf_write(sc, 0, R92C_RF_RCK_OS, 0x30000);
	r88e_rf_write(sc, 0, R92C_RF_TXPA_G(0), 0xf);
	r88e_rf_write(sc, 0, R92C_RF_TXPA_G(1), 0xf7ffa);
	rtwn_bb_write(sc, R92C_FPGA0_IQK, 0x80800000);

	/* IQ calibration settings. */
	rtwn_bb_write(sc, R92C_RX_IQK, 0x01004800);

	/* IQ calibration settings for chain 0. */
	rtwn_bb_write(sc, R92C_TX_IQK_TONE(0), 0x30008c1c);
	rtwn_bb_write(sc, R92C_RX_IQK_TONE(0), 0x10008c1c);
	rtwn_bb_write(sc, R92C_TX_IQK_PI(0), 0x82160c05);
	rtwn_bb_write(sc, R92C_RX_IQK_PI(0), 0x28160c05);

	/* LO calibration settings. */
	rtwn_bb_write(sc, R92C_IQK_AGC_RSP, 0x0046a911);

	/* We're doing LO and IQ calibration in one shot. */
	rtwn_bb_write(sc, R92C_IQK_AGC_PTS, 0xf9000000);
	rtwn_bb_write(sc, R92C_IQK_AGC_PTS, 0xf8000000);

	/* Give LO and IQ calibrations the time to complete. */
	rtwn_delay(sc, 10000);

	/* Read IQ calibration status. */
	status = rtwn_bb_read(sc, R92C_RX_POWER_IQK_AFTER(0));
	if (status & (1 << 27))
		return (1);	/* Rx failed. */

	/* Read Rx IQ calibration results. */
	rx[0] = MS(rtwn_bb_read(sc, R92C_RX_POWER_IQK_BEFORE(0)),
	    R92C_POWER_IQK_RESULT);
	rx[1] = MS(status, R92C_POWER_IQK_RESULT);
	if (rx[0] == 0x132 || rx[1] == 0x036)
		return (1);	/* Rx failed. */

	return (3);	/* Both Tx and Rx succeeded. */
}

static void
r88e_iq_calib_run(struct rtwn_softc *sc, int n, uint16_t tx[2],
     uint16_t rx[2], struct r88e_iq_cal_reg_vals *vals)
{
	/* Registers to save and restore during IQ calibration. */
	static const uint16_t reg_adda[16] = {
		0x85c, 0xe6c, 0xe70, 0xe74,
		0xe78, 0xe7c, 0xe80, 0xe84,
		0xe88, 0xe8c, 0xed0, 0xed4,
		0xed8, 0xedc, 0xee0, 0xeec
	};
	int i;
	uint32_t hssi_param1;

	if (n == 0) {
		for (i = 0; i < nitems(reg_adda); i++)
			vals->adda[i] = rtwn_bb_read(sc, reg_adda[i]);

		vals->txpause = rtwn_read_1(sc, R92C_TXPAUSE);
		vals->bcn_ctrl[0] = rtwn_read_1(sc, R92C_BCN_CTRL(0));
		vals->bcn_ctrl[1] = rtwn_read_1(sc, R92C_BCN_CTRL(1));
		vals->gpio_muxcfg = rtwn_read_4(sc, R92C_GPIO_MUXCFG);
	}

	rtwn_bb_write(sc, reg_adda[0], 0x0b1b25a0);
	for (i = 1; i < nitems(reg_adda); i++)
		rtwn_bb_write(sc, reg_adda[i], 0x0bdb25a0);

	hssi_param1 = rtwn_bb_read(sc, R92C_HSSI_PARAM1(0));
	if (!(hssi_param1 & R92C_HSSI_PARAM1_PI)) {
		rtwn_bb_write(sc, R92C_HSSI_PARAM1(0),
		    hssi_param1 | R92C_HSSI_PARAM1_PI);
		rtwn_bb_write(sc, R92C_HSSI_PARAM1(1),
		    hssi_param1 | R92C_HSSI_PARAM1_PI);
	}

	if (n == 0) {
		vals->cck0_afesetting = rtwn_bb_read(sc, R92C_CCK0_AFESETTING);
		vals->ofdm0_trxpathena =
		    rtwn_bb_read(sc, R92C_OFDM0_TRXPATHENA);
		vals->ofdm0_trmuxpar = rtwn_bb_read(sc, R92C_OFDM0_TRMUXPAR);
		vals->fpga0_rfifacesw0 =
		    rtwn_bb_read(sc, R92C_FPGA0_RFIFACESW(0));
		vals->fpga0_rfifacesw1 =
		    rtwn_bb_read(sc, R92C_FPGA0_RFIFACESW(1));
		vals->fpga0_rfifaceoe0 =
		    rtwn_bb_read(sc, R92C_FPGA0_RFIFACEOE(0));
		vals->fpga0_rfifaceoe1 =
		    rtwn_bb_read(sc, R92C_FPGA0_RFIFACEOE(1));
		vals->config_ant0 = rtwn_bb_read(sc, R92C_CONFIG_ANT(0));
		vals->config_ant1 = rtwn_bb_read(sc, R92C_CONFIG_ANT(1));
	}

	rtwn_bb_setbits(sc, R92C_CCK0_AFESETTING, 0, 0x0f000000);
	rtwn_bb_write(sc, R92C_OFDM0_TRXPATHENA, 0x03a05600);
	rtwn_bb_write(sc, R92C_OFDM0_TRMUXPAR, 0x000800e4);
	rtwn_bb_write(sc, R92C_FPGA0_RFIFACESW(1), 0x22204000);
	rtwn_bb_setbits(sc, R92C_FPGA0_RFIFACESW(0), 0, 0x04000400);
	rtwn_bb_setbits(sc, R92C_FPGA0_RFIFACEOE(0), 0x400, 0);
	rtwn_bb_setbits(sc, R92C_FPGA0_RFIFACEOE(1), 0x400, 0);

	rtwn_write_1(sc, R92C_TXPAUSE,
	    R92C_TX_QUEUE_AC | R92C_TX_QUEUE_MGT | R92C_TX_QUEUE_HIGH);
	rtwn_write_1(sc, R92C_BCN_CTRL(0),
	    vals->bcn_ctrl[0] & ~R92C_BCN_CTRL_EN_BCN);
	rtwn_write_1(sc, R92C_BCN_CTRL(1),
	    vals->bcn_ctrl[1] & ~R92C_BCN_CTRL_EN_BCN);
	rtwn_write_1(sc, R92C_GPIO_MUXCFG,
	    vals->gpio_muxcfg & ~R92C_GPIO_MUXCFG_ENBT);

	rtwn_bb_write(sc, R92C_CONFIG_ANT(0), 0x0f600000);

	rtwn_bb_write(sc, R92C_FPGA0_IQK, 0x80800000);
	rtwn_bb_write(sc, R92C_TX_IQK, 0x01007c00);
	rtwn_bb_write(sc, R92C_RX_IQK, 0x01004800);

	/* Run IQ calibration twice. */
	for (i = 0; i < 2; i++) {
		int ret;

		ret = r88e_iq_calib_chain(sc, tx, rx);
		if (ret == 0) {
			RTWN_DPRINTF(sc, RTWN_DEBUG_CALIB, "%s: Tx failed.\n",
			    __func__);
			tx[0] = 0xff;
			tx[1] = 0xff;
			rx[0] = 0xff;
			rx[1] = 0xff;
		} else if (ret == 1) {
			RTWN_DPRINTF(sc, RTWN_DEBUG_CALIB, "%s: Rx failed.\n",
			    __func__);
			rx[0] = 0xff;
			rx[1] = 0xff;
		} else if (ret == 3) {
			RTWN_DPRINTF(sc, RTWN_DEBUG_CALIB, "%s: Both Tx and Rx"
			    " succeeded.\n", __func__);
		}
	}

	RTWN_DPRINTF(sc, RTWN_DEBUG_CALIB,
	    "%s: results for run %d: tx[0] 0x%x, tx[1] 0x%x, rx[0] 0x%x, "
	    "rx[1] 0x%x\n", __func__, n, tx[0], tx[1], rx[0], rx[1]);

	rtwn_bb_write(sc, R92C_CCK0_AFESETTING, vals->cck0_afesetting);
	rtwn_bb_write(sc, R92C_OFDM0_TRXPATHENA, vals->ofdm0_trxpathena);
	rtwn_bb_write(sc, R92C_FPGA0_RFIFACESW(0), vals->fpga0_rfifacesw0);
	rtwn_bb_write(sc, R92C_FPGA0_RFIFACESW(1), vals->fpga0_rfifacesw1);
	rtwn_bb_write(sc, R92C_OFDM0_TRMUXPAR, vals->ofdm0_trmuxpar);
	rtwn_bb_write(sc, R92C_FPGA0_RFIFACEOE(0), vals->fpga0_rfifaceoe0);
	rtwn_bb_write(sc, R92C_FPGA0_RFIFACEOE(1), vals->fpga0_rfifaceoe1);
	rtwn_bb_write(sc, R92C_CONFIG_ANT(0), vals->config_ant0);
	rtwn_bb_write(sc, R92C_CONFIG_ANT(1), vals->config_ant1);

	rtwn_bb_write(sc, R92C_FPGA0_IQK, 0);
	rtwn_bb_write(sc, R92C_LSSI_PARAM(0), 0x00032ed3);

	if (n != 0) {
		if (!(hssi_param1 & R92C_HSSI_PARAM1_PI)) {
			rtwn_bb_write(sc, R92C_HSSI_PARAM1(0), hssi_param1);
			rtwn_bb_write(sc, R92C_HSSI_PARAM1(1), hssi_param1);
		}

		for (i = 0; i < nitems(reg_adda); i++)
			rtwn_bb_write(sc, reg_adda[i], vals->adda[i]);

		rtwn_write_1(sc, R92C_TXPAUSE, vals->txpause);
		rtwn_write_1(sc, R92C_BCN_CTRL(0), vals->bcn_ctrl[0]);
		rtwn_write_1(sc, R92C_BCN_CTRL(1), vals->bcn_ctrl[1]);
		rtwn_write_4(sc, R92C_GPIO_MUXCFG, vals->gpio_muxcfg);
	}
}

#define RTWN_IQ_CAL_MAX_TOLERANCE 5
static int
r88e_iq_calib_compare_results(struct rtwn_softc *sc, uint16_t tx1[2],
    uint16_t rx1[2], uint16_t tx2[2], uint16_t rx2[2])
{
	int i, tx_ok, rx_ok;

	tx_ok = rx_ok = 0;
	for (i = 0; i < 2; i++)	{
		if (tx1[i] == 0xff || tx2[i] == 0xff ||
		    rx1[i] == 0xff || rx2[i] == 0xff)
			continue;

		tx_ok = (abs(tx1[i] - tx2[i]) <= RTWN_IQ_CAL_MAX_TOLERANCE);
		rx_ok = (abs(rx1[i] - rx2[i]) <= RTWN_IQ_CAL_MAX_TOLERANCE);
	}

	return (tx_ok && rx_ok);
}
#undef RTWN_IQ_CAL_MAX_TOLERANCE

static void
r88e_iq_calib_write_results(struct rtwn_softc *sc, uint16_t tx[2],
    uint16_t rx[2])
{
	uint32_t reg, val, x;
	long y, tx_c;

	if (tx[0] == 0xff || tx[1] == 0xff)
		return;

	reg = rtwn_bb_read(sc, R92C_OFDM0_TXIQIMBALANCE(0));
	val = ((reg >> 22) & 0x3ff);
	x = tx[0];
	if (x & 0x00000200)
		x |= 0xfffffc00;
	reg = (((x * val) >> 8) & 0x3ff);
	rtwn_bb_setbits(sc, R92C_OFDM0_TXIQIMBALANCE(0), 0x3ff, reg);
	rtwn_bb_setbits(sc, R92C_OFDM0_ECCATHRESHOLD, 0x80000000,
	    ((x * val) & 0x80) << 24);

	y = tx[1];
	if (y & 0x00000200)
		y |= 0xfffffc00;
	tx_c = (y * val) >> 8;
	rtwn_bb_setbits(sc, R92C_OFDM0_TXAFE(0), 0xf0000000,
	    (tx_c & 0x3c0) << 22);
	rtwn_bb_setbits(sc, R92C_OFDM0_TXIQIMBALANCE(0), 0x003f0000,
	    (tx_c & 0x3f) << 16);
	rtwn_bb_setbits(sc, R92C_OFDM0_ECCATHRESHOLD, 0x20000000,
	    ((y * val) & 0x80) << 22);

	if (rx[0] == 0xff || rx[1] == 0xff)
		return;

	rtwn_bb_setbits(sc, R92C_OFDM0_RXIQIMBALANCE(0), 0x3ff,
	    rx[0] & 0x3ff);
	rtwn_bb_setbits(sc, R92C_OFDM0_RXIQIMBALANCE(0), 0xfc00,
	    (rx[1] & 0x3f) << 10);
	rtwn_bb_setbits(sc, R92C_OFDM0_RXIQEXTANTA, 0xf0000000,
	    (rx[1] & 0x3c0) << 22);
}

#define RTWN_IQ_CAL_NRUN	3
static void
r88e_iq_calib(struct rtwn_softc *sc)
{
	struct r88e_iq_cal_reg_vals vals;
	uint16_t tx[RTWN_IQ_CAL_NRUN][2], rx[RTWN_IQ_CAL_NRUN][2];
	int n, valid;

	KASSERT(sc->ntxchains == 1,
	    ("%s: only 1T1R configuration is supported!\n", __func__));

	valid = 0;
	for (n = 0; n < RTWN_IQ_CAL_NRUN; n++) {
		r88e_iq_calib_run(sc, n, tx[n], rx[n], &vals);

		if (n == 0)
			continue;

		/* Valid results remain stable after consecutive runs. */
		valid = r88e_iq_calib_compare_results(sc, tx[n - 1],
		    rx[n - 1], tx[n], rx[n]);
		if (valid)
			break;
	}

	if (valid)
		r88e_iq_calib_write_results(sc, tx[n], rx[n]);
}
#undef RTWN_IQ_CAL_NRUN

static void
r92c_lc_calib(struct rtwn_softc *sc)
{
	uint32_t rf_ac[2];
	uint8_t txmode;
	int i;

	txmode = rtwn_read_1(sc, R92C_OFDM1_LSTF + 3);
	if ((txmode & 0x70) != 0) {
		/* Disable all continuous Tx. */
		rtwn_write_1(sc, R92C_OFDM1_LSTF + 3, txmode & ~0x70);

		/* Set RF mode to standby mode. */
		for (i = 0; i < sc->nrxchains; i++) {
			rf_ac[i] = r92c_rf_read(sc, i, R92C_RF_AC);
			r88e_rf_write(sc, i, R92C_RF_AC,
			    RW(rf_ac[i], R92C_RF_AC_MODE,
				R92C_RF_AC_MODE_STANDBY));
		}
	} else {
		/* Block all Tx queues. */
		rtwn_write_1(sc, R92C_TXPAUSE, R92C_TX_QUEUE_ALL);
	}
	/* Start calibration. */
	r88e_rf_setbits(sc, 0, R92C_RF_CHNLBW, 0, R92C_RF_CHNLBW_LCSTART);

	/* Give calibration the time to complete. */
	rtwn_delay(sc, 100000);	/* 100ms */

	/* Restore configuration. */
	if ((txmode & 0x70) != 0) {
		/* Restore Tx mode. */
		rtwn_write_1(sc, R92C_OFDM1_LSTF + 3, txmode);
		/* Restore RF mode. */
		for (i = 0; i < sc->nrxchains; i++)
			r88e_rf_write(sc, i, R92C_RF_AC, rf_ac[i]);
	} else {
		/* Unblock all Tx queues. */
		rtwn_write_1(sc, R92C_TXPAUSE, 0x00);
	}
}

static void
r88e_temp_measure(struct rtwn_softc *sc)
{
	r88e_rf_write(sc, 0, R88E_RF_T_METER, R88E_RF_T_METER_START);
}

static uint8_t
r88e_temp_read(struct rtwn_softc *sc)
{
	return (MS(r92c_rf_read(sc, 0, R88E_RF_T_METER),
	    R88E_RF_T_METER_VAL));
}

/* ---- rtl8188e/usb/r88eu_init.c (power) ---- */

static int
r88eu_power_on(struct rtwn_softc *sc)
{
#define RTWN_CHK(res) do {	\
	if (res != 0)		\
		return (EIO);	\
} while(0)
	int ntries;

	/* Wait for power ready bit. */
	for (ntries = 0; ntries < 5000; ntries++) {
		if (rtwn_read_4(sc, R92C_APS_FSMCO) & R92C_APS_FSMCO_SUS_HOST)
			break;
		rtwn_delay(sc, 10);
	}
	if (ntries == 5000) {
		device_printf(sc->sc_dev,
		    "timeout waiting for chip power up\n");
		return (ETIMEDOUT);
	}

	/* Reset BB. */
	RTWN_CHK(rtwn_setbits_1(sc, R92C_SYS_FUNC_EN,
	    R92C_SYS_FUNC_EN_BBRSTB | R92C_SYS_FUNC_EN_BB_GLB_RST, 0));

	RTWN_CHK(rtwn_setbits_1(sc, R92C_AFE_XTAL_CTRL + 2, 0, 0x80));

	/* Disable HWPDN. */
	RTWN_CHK(rtwn_setbits_1_shift(sc, R92C_APS_FSMCO,
	    R92C_APS_FSMCO_APDM_HPDN, 0, 1));

	/* Disable WL suspend. */
	RTWN_CHK(rtwn_setbits_1_shift(sc, R92C_APS_FSMCO,
	    R92C_APS_FSMCO_AFSM_HSUS | R92C_APS_FSMCO_AFSM_PCIE, 0, 1));

	RTWN_CHK(rtwn_setbits_1_shift(sc, R92C_APS_FSMCO,
	    0, R92C_APS_FSMCO_APFM_ONMAC, 1));
	for (ntries = 0; ntries < 5000; ntries++) {
		if (!(rtwn_read_2(sc, R92C_APS_FSMCO) &
		    R92C_APS_FSMCO_APFM_ONMAC))
			break;
		rtwn_delay(sc, 10);
	}
	if (ntries == 5000)
		return (ETIMEDOUT);

	/* Enable LDO normal mode. */
	RTWN_CHK(rtwn_setbits_1(sc, R92C_LPLDO_CTRL,
	    R92C_LPLDO_CTRL_SLEEP, 0));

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
r88eu_power_off(struct rtwn_softc *sc)
{
	uint8_t reg;
	int error, ntries;

	/* Disable any kind of TX reports. */
	error = rtwn_setbits_1(sc, R88E_TX_RPT_CTRL,
	    R88E_TX_RPT1_ENA | R88E_TX_RPT2_ENA, 0);
	if (error == ENXIO)	/* hardware gone */
		return;

	/* Stop Rx. */
	rtwn_write_1(sc, R92C_CR, 0);

	/* Move card to Low Power State. */
	/* Block all Tx queues. */
	rtwn_write_1(sc, R92C_TXPAUSE, R92C_TX_QUEUE_ALL);

	for (ntries = 0; ntries < 10; ntries++) {
		/* Should be zero if no packet is transmitting. */
		if (rtwn_read_4(sc, R88E_SCH_TXCMD) == 0)
			break;

		rtwn_delay(sc, 5000);
	}
	if (ntries == 10) {
		device_printf(sc->sc_dev, "%s: failed to block Tx queues\n",
		    __func__);
		/* nbt_wifi: on with it all the same (FreeBSD: return). A chip whose sending hangs is the one that has to
		 * be switched off */
	}

	/* CCK and OFDM are disabled, and clock are gated. */
	rtwn_setbits_1(sc, R92C_SYS_FUNC_EN, R92C_SYS_FUNC_EN_BBRSTB, 0);

	rtwn_delay(sc, 1);

	/* Reset MAC TRX */
	rtwn_write_1(sc, R92C_CR,
	    R92C_CR_HCI_TXDMA_EN | R92C_CR_HCI_RXDMA_EN |
	    R92C_CR_TXDMA_EN | R92C_CR_RXDMA_EN |
	    R92C_CR_PROTOCOL_EN | R92C_CR_SCHEDULE_EN);

	/* check if removed later */
	rtwn_setbits_1_shift(sc, R92C_CR, R92C_CR_ENSEC, 0, 1);

	/* Respond TxOK to scheduler */
	rtwn_setbits_1(sc, R92C_DUAL_TSF_RST, 0, 0x20);

	/* If firmware in ram code, do reset. */
	if (rtwn_read_1(sc, R92C_MCUFWDL) & R92C_MCUFWDL_RDY)
		r88e_fw_reset(sc, RTWN_FW_RESET_SHUTDOWN);

	/* Reset MCU ready status. */
	rtwn_write_1(sc, R92C_MCUFWDL, 0);

	/* Disable 32k. */
	rtwn_setbits_1(sc, R88E_32K_CTRL, 0x01, 0);

	/* Move card to Disabled state. */
	/* Turn off RF. */
	rtwn_write_1(sc, R92C_RF_CTRL, 0);

	/* LDO Sleep mode. */
	rtwn_setbits_1(sc, R92C_LPLDO_CTRL, 0, R92C_LPLDO_CTRL_SLEEP);

	/* Turn off MAC by HW state machine */
	rtwn_setbits_1_shift(sc, R92C_APS_FSMCO, 0,
	    R92C_APS_FSMCO_APFM_OFF, 1);

	for (ntries = 0; ntries < 10; ntries++) {
		/* Wait until it will be disabled. */
		if ((rtwn_read_2(sc, R92C_APS_FSMCO) &
		    R92C_APS_FSMCO_APFM_OFF) == 0)
			break;

		rtwn_delay(sc, 5000);
	}
	if (ntries == 10) {
		device_printf(sc->sc_dev, "%s: could not turn off MAC\n",
		    __func__);
		return;
	}

	/* schmit trigger */
	rtwn_setbits_1(sc, R92C_AFE_XTAL_CTRL + 2, 0, 0x80);

	/* Enable WL suspend. */
	rtwn_setbits_1_shift(sc, R92C_APS_FSMCO,
	    R92C_APS_FSMCO_AFSM_PCIE, R92C_APS_FSMCO_AFSM_HSUS, 1);

	/* Enable bandgap mbias in suspend. */
	rtwn_write_1(sc, R92C_APS_FSMCO + 3, 0);

	/* Clear SIC_EN register. */
	rtwn_setbits_1(sc, R92C_GPIO_MUXCFG + 1, 0x10, 0);

	/* Set USB suspend enable local register */
	rtwn_setbits_1(sc, R92C_USB_SUSPEND, 0, 0x10);

	/* Reset MCU IO Wrapper. */
	reg = rtwn_read_1(sc, R92C_RSV_CTRL + 1);
	rtwn_write_1(sc, R92C_RSV_CTRL + 1, reg & ~0x08);
	rtwn_write_1(sc, R92C_RSV_CTRL + 1, reg | 0x08);

	/* marked as 'For Power Consumption' code. */
	rtwn_write_1(sc, R92C_GPIO_OUT, rtwn_read_1(sc, R92C_GPIO_IN));
	rtwn_write_1(sc, R92C_GPIO_IOSEL, 0xff);

	rtwn_write_1(sc, R92C_GPIO_IO_SEL,
	    rtwn_read_1(sc, R92C_GPIO_IO_SEL) << 4);
	rtwn_setbits_1(sc, R92C_GPIO_MOD, 0, 0x0f);

	/* Set LNA, TRSW, EX_PA Pin to output mode. */
	rtwn_write_4(sc, R88E_BB_PAD_CTRL, 0x00080808);
}

/* ---- rtl8192c/r92c_llt.c, r92c_init.c, if_rtwn.c: pages, DMA, MAC ---- */

static int
r92c_llt_write(struct rtwn_softc *sc, uint32_t addr, uint32_t data)
{
	int ntries, error;

	error = rtwn_write_4(sc, R92C_LLT_INIT,
	    SM(R92C_LLT_INIT_OP, R92C_LLT_INIT_OP_WRITE) |
	    SM(R92C_LLT_INIT_ADDR, addr) |
	    SM(R92C_LLT_INIT_DATA, data));
	if (error != 0)
		return (error);
	/* Wait for write operation to complete. */
	for (ntries = 0; ntries < 20; ntries++) {
		if (MS(rtwn_read_4(sc, R92C_LLT_INIT), R92C_LLT_INIT_OP) ==
		    R92C_LLT_INIT_OP_NO_ACTIVE)
			return (0);
		rtwn_delay(sc, 10);
	}
	return (ETIMEDOUT);
}

static int
r92c_llt_init(struct rtwn_softc *sc)
{
	int i, error;

	/* Reserve pages [0; page_count]. */
	for (i = 0; i < sc->page_count; i++) {
		if ((error = r92c_llt_write(sc, i, i + 1)) != 0)
			return (error);
	}
	/* NB: 0xff indicates end-of-list. */
	if ((error = r92c_llt_write(sc, i, 0xff)) != 0)
		return (error);
	/*
	 * Use pages [page_count + 1; pktbuf_count - 1]
	 * as ring buffer.
	 */
	for (++i; i < sc->pktbuf_count - 1; i++) {
		if ((error = r92c_llt_write(sc, i, i + 1)) != 0)
			return (error);
	}
	/* Make the last page point to the beginning of the ring buffer. */
	error = r92c_llt_write(sc, i, sc->page_count + 1);
	return (error);
}

static int
r92c_check_condition(struct rtwn_softc *sc, const uint8_t cond[])
{
	/* nbt_wifi: r88e_priv.h has no conditional tables (the board masks left out) */
	(void)sc;
	return (cond[0] == 0);
}

static int
r92c_set_page_size(struct rtwn_softc *sc)
{
	return (rtwn_write_1(sc, R92C_PBP, SM(R92C_PBP_PSRX, R92C_PBP_128) |
	    SM(R92C_PBP_PSTX, R92C_PBP_128)) == 0);
}

static void
rtwn_usb_setup_queues(struct rtwn_softc *sc)
{
	int hasnq, haslq, nqueues, nqpages, nrempages;

	/* Get Tx queues to USB endpoints mapping. */
	hasnq = haslq = 0;
	switch (sc->ntx) {
	case 4:
	case 3:
		haslq = 1;
		/* FALLTHROUGH */
	case 2:
		hasnq = 1;
		/* FALLTHROUGH */
	default:
		break;
	}
	nqueues = 1 + hasnq + haslq;

	/* Get the number of pages for each queue. */
	nqpages = (sc->page_count - sc->npubqpages) / nqueues;

	/*
	 * The remaining pages are assigned to the high priority
	 * queue.
	 */
	nrempages = (sc->page_count - sc->npubqpages) % nqueues;

	sc->nhqpages = nqpages + nrempages;
	sc->nnqpages = (hasnq ? nqpages : 0);
	sc->nlqpages = (haslq ? nqpages : 0);
}

static int
r92cu_set_qmap(struct rtwn_softc *sc)
{
	switch (sc->ntx) {
	case 1:
		return (rtwn_write_2(sc, R92C_TRXDMA_CTRL,
		    R92C_TRXDMA_CTRL_QMAP_HQ));
	case 2:
		return (rtwn_write_2(sc, R92C_TRXDMA_CTRL,
		    R92C_TRXDMA_CTRL_QMAP_HQ_NQ));
	default:
		return (rtwn_write_2(sc, R92C_TRXDMA_CTRL,
		    R92C_TRXDMA_CTRL_QMAP_3EP));
	}
}

static int
rtwn_dma_init(struct rtwn_softc *sc)
{
#define RTWN_CHK(res) do {	\
	if (res != 0)		\
		return (EIO);	\
} while(0)
	uint8_t tx_boundary;
	int error;

	/* Initialize LLT table. */
	error = r92c_llt_init(sc);
	if (error != 0)
		return (error);

	/* nbt_wifi: sc_enable_mac_txrx is a no-op on the RTL8188EU */

	/* Set the number of pages for each queue. */
	RTWN_DPRINTF(sc, RTWN_DEBUG_RESET,
	    "%s: pages per queue: high %d, normal %d, low %d, public %d\n",
	    __func__, sc->nhqpages, sc->nnqpages, sc->nlqpages,
	    sc->npubqpages);

	RTWN_CHK(rtwn_write_1(sc, R92C_RQPN_NPQ, sc->nnqpages));
	RTWN_CHK(rtwn_write_4(sc, R92C_RQPN,
	    /* Set number of pages for public queue. */
	    SM(R92C_RQPN_PUBQ, sc->npubqpages) |
	    /* Set number of pages for high priority queue. */
	    SM(R92C_RQPN_HPQ, sc->nhqpages) |
	    /* Set number of pages for low priority queue. */
	    SM(R92C_RQPN_LPQ, sc->nlqpages) |
	    /* Load values. */
	    R92C_RQPN_LD));

	/* Initialize TX buffer boundary. */
	KASSERT(sc->page_count < 255 && sc->page_count > 0,
	    ("page_count is %d\n", sc->page_count));
	tx_boundary = sc->page_count + 1;
	RTWN_CHK(rtwn_write_1(sc, R92C_TXPKTBUF_BCNQ_BDNY, tx_boundary));
	RTWN_CHK(rtwn_write_1(sc, R92C_TXPKTBUF_MGQ_BDNY, tx_boundary));
	RTWN_CHK(rtwn_write_1(sc, R92C_TXPKTBUF_WMAC_LBK_BF_HD, tx_boundary));
	RTWN_CHK(rtwn_write_1(sc, R92C_TRXFF_BNDY, tx_boundary));
	RTWN_CHK(rtwn_write_1(sc, R92C_TDECTRL + 1, tx_boundary));

	/* nbt_wifi: sc_init_bcnq1_boundary is a no-op on the RTL8188EU */

	/* Set queue to USB pipe mapping. */
	/* Note: PCIe devices are using some magic number here. */
	error = r92cu_set_qmap(sc);
	if (error != 0)
		return (error);

	/* Configure Tx/Rx DMA (PCIe): nbt_wifi: none on USB */

	/* Set Tx/Rx transfer page boundary. */
	RTWN_CHK(rtwn_write_2(sc, R92C_TRXFF_BNDY + 2,
	    sc->rx_dma_size - 1));

	/* Set Tx/Rx transfer page size. */
	if (!r92c_set_page_size(sc))
		return (EIO);

	return (0);
}

static int
rtwn_mac_init(struct rtwn_softc *sc)
{
	int i, error;

	/* Write MAC initialization values. */
	for (i = 0; i < sc->mac_size; i++) {
		error = rtwn_write_1(sc, sc->mac_prog[i].reg,
		    sc->mac_prog[i].val);
		if (error != 0)
			return (error);
	}

	return (0);
}

static void
rtwn_mrr_init(struct rtwn_softc *sc)
{
	int i;

	/* Drop rate index by 1 per retry. */
	for (i = 0; i < R92C_DARFRC_SIZE; i++) {
		rtwn_write_1(sc, R92C_DARFRC + i, i + 1);
		rtwn_write_1(sc, R92C_RARFRC + i, i + 1);
	}
}

static void
rtwn_set_mode(struct rtwn_softc *sc, uint8_t mode, int id)
{

	rtwn_setbits_1(sc, R92C_MSR, R92C_MSR_MASK << id * 2, mode << id * 2);
}

static int
rtwn_set_bssid(struct rtwn_softc *sc, const uint8_t *bssid, int id)
{
	int error;

	error = rtwn_write_4(sc, R92C_BSSID(id), le32dec(&bssid[0]));
	if (error != 0)
		return (error);
	error = rtwn_write_2(sc, R92C_BSSID(id) + 4, le16dec(&bssid[4]));

	return (error);
}

static int
rtwn_set_macaddr(struct rtwn_softc *sc, const uint8_t *addr, int id)
{
	int error;

	error = rtwn_write_4(sc, R92C_MACID(id), le32dec(&addr[0]));
	if (error != 0)
		return (error);
	error = rtwn_write_2(sc, R92C_MACID(id) + 4, le16dec(&addr[4]));

	return (error);
}

static void
r92c_init_beacon_timer(struct rtwn_softc *sc)
{
	rtwn_write_1(sc, R92C_DRVERLYINT, 0x05);
}

static void
rtwn_init_beacon_reg(struct rtwn_softc *sc)
{
	rtwn_write_1(sc, R92C_BCN_CTRL(0), R92C_BCN_CTRL_DIS_TSF_UDT0);
	rtwn_write_1(sc, R92C_BCN_CTRL(1), R92C_BCN_CTRL_DIS_TSF_UDT0);
	rtwn_write_2(sc, R92C_TBTT_PROHIBIT, 0x6404);
	r92c_init_beacon_timer(sc);
	rtwn_write_1(sc, R92C_BCNDMATIM, 0x02);
	rtwn_write_2(sc, R92C_BCNTCFG, 0x660f);
}

static void
rtwn_set_ack_preamble(struct rtwn_softc *sc)
{
	uint32_t reg;

	reg = rtwn_read_4(sc, R92C_WMAC_TRXPTCL_CTL);
	if (sc->sc_ic.ic_flags & IEEE80211_F_SHPREAMBLE)
		reg |= R92C_WMAC_TRXPTCL_SHPRE;
	else
		reg &= ~R92C_WMAC_TRXPTCL_SHPRE;
	rtwn_write_4(sc, R92C_WMAC_TRXPTCL_CTL, reg);
}

static void
rtwn_usb_drop_incorrect_tx(struct rtwn_softc *sc)
{

	rtwn_setbits_1_shift(sc, R92C_TXDMA_OFFSET_CHK, 0,
	    R92C_TXDMA_OFFSET_DROP_DATA_EN, 1);
}

static void
r92c_init_edca(struct rtwn_softc *sc)
{
	/* SIFS */
	rtwn_write_2(sc, R92C_SPEC_SIFS, 0x100a);
	rtwn_write_2(sc, R92C_MAC_SPEC_SIFS, 0x100a);
	rtwn_write_2(sc, R92C_SIFS_CCK, 0x100a);
	rtwn_write_2(sc, R92C_SIFS_OFDM, 0x100a);
	/* TXOP */
	rtwn_write_4(sc, R92C_EDCA_BE_PARAM, 0x005ea42b);
	rtwn_write_4(sc, R92C_EDCA_BK_PARAM, 0x0000a44f);
	rtwn_write_4(sc, R92C_EDCA_VI_PARAM, 0x005ea324);
	rtwn_write_4(sc, R92C_EDCA_VO_PARAM, 0x002fa226);
}

static void
r92cu_init_tx_agg(struct rtwn_softc *sc)
{
	uint32_t reg;

	reg = rtwn_read_4(sc, R92C_TDECTRL);
	reg = RW(reg, R92C_TDECTRL_BLK_DESC_NUM, sc->tx_agg_desc_num);
	rtwn_write_4(sc, R92C_TDECTRL, reg);
}

/* ---- rtl8192c/r92c_init.c, rtl8188e/r88e_init.c, usb/r88eu_init.c: BB, RF, interrupts ---- */

static void
r92c_init_bb_common(struct rtwn_softc *sc)
{
	struct r92c_softc *rs = R92C_PRIV(sc);
	int i, j;

	/* Write BB initialization values. */
	for (i = 0; i < sc->bb_size; i++) {
		const struct rtwn_bb_prog *bb_prog = &sc->bb_prog[i];

		while (!r92c_check_condition(sc, bb_prog->cond)) {
			KASSERT(bb_prog->next != NULL,
			    ("%s: wrong condition value (i %d)\n",
			    __func__, i));
			bb_prog = bb_prog->next;
		}

		for (j = 0; j < bb_prog->count; j++) {
			RTWN_DPRINTF(sc, RTWN_DEBUG_RESET,
			    "BB: reg 0x%03x, val 0x%08x\n",
			    bb_prog->reg[j], bb_prog->val[j]);

			rtwn_bb_write(sc, bb_prog->reg[j], bb_prog->val[j]);
			rtwn_delay(sc, 1);
		}
	}

	if (rs->chip & R92C_CHIP_92C_1T2R) {
		/* 8192C 1T only configuration. */
		rtwn_bb_setbits(sc, R92C_FPGA0_TXINFO, 0x03, 0x02);
		rtwn_bb_setbits(sc, R92C_FPGA1_TXINFO, 0x300033, 0x200022);
		rtwn_bb_setbits(sc, R92C_CCK0_AFESETTING, 0xff000000,
		    0x45000000);
		rtwn_bb_setbits(sc, R92C_OFDM0_TRXPATHENA, 0xff, 0x23);
		rtwn_bb_setbits(sc, R92C_OFDM0_AGCPARAM1, 0x30, 0x10);

		rtwn_bb_setbits(sc, 0xe74, 0x0c000000, 0x08000000);
		rtwn_bb_setbits(sc, 0xe78, 0x0c000000, 0x08000000);
		rtwn_bb_setbits(sc, 0xe7c, 0x0c000000, 0x08000000);
		rtwn_bb_setbits(sc, 0xe80, 0x0c000000, 0x08000000);
		rtwn_bb_setbits(sc, 0xe88, 0x0c000000, 0x08000000);
	}

	/* Write AGC values. */
	for (i = 0; i < sc->agc_size; i++) {
		const struct rtwn_agc_prog *agc_prog = &sc->agc_prog[i];

		while (!r92c_check_condition(sc, agc_prog->cond)) {
			KASSERT(agc_prog->next != NULL,
			    ("%s: wrong condition value (2) (i %d)\n",
			    __func__, i));
			agc_prog = agc_prog->next;
		}

		for (j = 0; j < agc_prog->count; j++) {
			RTWN_DPRINTF(sc, RTWN_DEBUG_RESET,
			    "AGC: val 0x%08x\n", agc_prog->val[j]);

			rtwn_bb_write(sc, R92C_OFDM0_AGCRSSITABLE,
			    agc_prog->val[j]);
			rtwn_delay(sc, 1);
		}
	}

	if (rtwn_bb_read(sc, R92C_HSSI_PARAM2(0)) & R92C_HSSI_PARAM2_CCK_HIPWR)
		sc->sc_flags |= RTWN_FLAG_CCK_HIPWR;
}

static void
r88e_crystalcap_write(struct rtwn_softc *sc)
{
	struct r92c_softc *rs = R92C_PRIV(sc);
	uint32_t reg;
	uint8_t val;

	val = rs->crystalcap & 0x3f;
	reg = rtwn_bb_read(sc, R92C_AFE_XTAL_CTRL);
	rtwn_bb_write(sc, R92C_AFE_XTAL_CTRL,
	    RW(reg, R92C_AFE_XTAL_CTRL_ADDR, val | val << 6));
}

#define R88EU_AGCCORE1	0x69553400	/* its other bits; 0x69553422, then 0x69553420 in FreeBSD */
static void
r88e_init_bb_common(struct rtwn_softc *sc)
{
	r92c_init_bb_common(sc);

	rtwn_bb_write(sc, R92C_OFDM0_AGCCORE1(0), R88EU_AGCCORE1 | (RTWN_GAIN_START + 2));
	rtwn_delay(sc, 1);
	rtwn_bb_write(sc, R92C_OFDM0_AGCCORE1(0), R88EU_AGCCORE1 | RTWN_GAIN_START);
	rtwn_delay(sc, 1);

	r88e_crystalcap_write(sc);
}

static void
r88eu_init_bb(struct rtwn_softc *sc)
{

	/* Enable BB and RF. */
	rtwn_setbits_2(sc, R92C_SYS_FUNC_EN, 0,
	    R92C_SYS_FUNC_EN_BBRSTB | R92C_SYS_FUNC_EN_BB_GLB_RST |
	    R92C_SYS_FUNC_EN_DIO_RF);

	rtwn_write_1(sc, R92C_RF_CTRL,
	    R92C_RF_CTRL_EN | R92C_RF_CTRL_RSTB | R92C_RF_CTRL_SDMRSTB);
	rtwn_write_1(sc, R92C_SYS_FUNC_EN,
	    R92C_SYS_FUNC_EN_USBA | R92C_SYS_FUNC_EN_USBD |
	    R92C_SYS_FUNC_EN_BB_GLB_RST | R92C_SYS_FUNC_EN_BBRSTB);

	r88e_init_bb_common(sc);
}

static int
r92c_init_rf_chain(struct rtwn_softc *sc,
    const struct rtwn_rf_prog *rf_prog, int chain)
{
	int i, j;

	RTWN_DPRINTF(sc, RTWN_DEBUG_RESET, "%s: chain %d\n",
	    __func__, chain);

	for (i = 0; rf_prog[i].reg != NULL; i++) {
		const struct rtwn_rf_prog *prog = &rf_prog[i];

		while (!r92c_check_condition(sc, prog->cond)) {
			KASSERT(prog->next != NULL,
			    ("%s: wrong condition value (i %d)\n",
			    __func__, i));
			prog = prog->next;
		}

		for (j = 0; j < prog->count; j++) {
			RTWN_DPRINTF(sc, RTWN_DEBUG_RESET,
			    "RF: reg 0x%02x, val 0x%05x\n",
			    prog->reg[j], prog->val[j]);
			/*
			 * These are fake RF registers offsets that
			 * indicate a delay is required.
			 */
			/* NB: we are using 'value' to store required delay. */
			if (prog->reg[j] > 0xf8) {
				rtwn_delay(sc, prog->val[j]);
				continue;
			}

			r88e_rf_write(sc, chain, prog->reg[j], prog->val[j]);
			rtwn_delay(sc, 1);
		}
	}

	return (i);
}

static void
r92c_init_rf(struct rtwn_softc *sc)
{
	struct r92c_softc *rs = R92C_PRIV(sc);
	uint32_t reg, type;
	int i, chain, idx, off;

	for (chain = 0, i = 0; chain < sc->nrxchains; chain++, i++) {
		/* Save RF_ENV control type. */
		idx = chain / 2;
		off = (chain % 2) * 16;
		reg = rtwn_bb_read(sc, R92C_FPGA0_RFIFACESW(idx));
		type = (reg >> off) & 0x10;

		/* Set RF_ENV enable. */
		rtwn_bb_setbits(sc, R92C_FPGA0_RFIFACEOE(chain),
		    0, 0x100000);
		rtwn_delay(sc, 1);
		/* Set RF_ENV output high. */
		rtwn_bb_setbits(sc, R92C_FPGA0_RFIFACEOE(chain),
		    0, 0x10);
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
		rtwn_bb_setbits(sc, R92C_FPGA0_RFIFACESW(idx),
		    0x10 << off, type << off);

		/* Cache RF register CHNLBW. */
		rs->rf_chnlbw[chain] = r92c_rf_read(sc, chain,
		    R92C_RF_CHNLBW);
	}

	if ((rs->chip & (R92C_CHIP_UMC_A_CUT | R92C_CHIP_92C)) ==
	    R92C_CHIP_UMC_A_CUT) {
		r88e_rf_write(sc, 0, R92C_RF_RX_G1, 0x30255);
		r88e_rf_write(sc, 0, R92C_RF_RX_G2, 0x50a00);
	}

	/* Turn CCK and OFDM blocks on. */
	rtwn_bb_setbits(sc, R92C_FPGA0_RFMOD, 0, R92C_RFMOD_CCK_EN);
	rtwn_bb_setbits(sc, R92C_FPGA0_RFMOD, 0, R92C_RFMOD_OFDM_EN);
}

static void
r88eu_init_intr(struct rtwn_softc *sc)
{
	/* TODO: adjust */
	rtwn_write_4(sc, R88E_HISR, 0xffffffff);
	rtwn_write_4(sc, R88E_HIMR, R88E_HIMR_CPWM | R88E_HIMR_CPWM2 |
	    R88E_HIMR_TBDER | R88E_HIMR_PSTIMEOUT);
	rtwn_write_4(sc, R88E_HIMRE, R88E_HIMRE_RXFOVW |
	    R88E_HIMRE_TXFOVW | R88E_HIMRE_RXERR | R88E_HIMRE_TXERR);
	rtwn_setbits_1(sc, R92C_USB_SPECIAL_OPTION, 0,
	    R92C_USB_SPECIAL_OPTION_INT_BULK_SEL);
}

static void
r88eu_init_rx_agg(struct rtwn_softc *sc)
{
	/* XXX merge? */
	rtwn_setbits_1(sc, R92C_TRXDMA_CTRL, 0,
	    R92C_TRXDMA_CTRL_RXDMA_AGG_EN);
	/* XXX dehardcode */
	rtwn_write_1(sc, R92C_RXDMA_AGG_PG_TH, 48);
	rtwn_write_1(sc, R92C_RXDMA_AGG_PG_TH + 1, 4);
}

static void
r88eu_post_init(struct rtwn_softc *sc)
{

	/* Enable per-packet TX report (RPT1); nbt_wifi: not the timer's (RPT2), the rate is fixed, with the chip's own
	 * fallback per retry */
	rtwn_setbits_1(sc, R88E_TX_RPT_CTRL, R88E_TX_RPT2_ENA, R88E_TX_RPT1_ENA);

	/* Disable Tx if MACID is not associated. */
	rtwn_write_4(sc, R88E_MACID_NO_LINK, 0xffffffff);
	rtwn_write_4(sc, R88E_MACID_NO_LINK + 4, 0xffffffff);
	r88e_macid_enable_link(sc, RTWN_MACID_BC, 1);

	/* Perform LO and IQ calibrations. */
	r88e_iq_calib(sc);
	/* Perform LC calibration. */
	r92c_lc_calib(sc);

	rtwn_write_1(sc, R92C_USB_HRPWM, 0);
}

/* ---- rtl8188e/r88e_chan.c, rtl8192c/r92c_chan.c ---- */

static int
r88e_get_power_group(struct rtwn_softc *sc, struct ieee80211_channel *c)
{
	uint8_t chan;
	int group;

	chan = rtwn_chan2centieee(c);
	if (IEEE80211_IS_CHAN_2GHZ(c)) {
		if (chan <= 2)			group = 0;
		else if (chan <= 5)		group = 1;
		else if (chan <= 8)		group = 2;
		else if (chan <= 11)		group = 3;
		else if (chan <= 13)		group = 4;
		else if (chan <= 14)		group = 5;
		else {
			KASSERT(0, ("wrong 2GHz channel %d!\n", chan));
			return (-1);
		}
	} else {
		KASSERT(0, ("wrong channel band (flags %08X)\n", c->ic_flags));
		return (-1);
	}

	return (group);
}

static void
r88e_get_txpower(struct rtwn_softc *sc, int chain,
    struct ieee80211_channel *c, uint8_t power[RTWN_RIDX_COUNT])
{
	struct r92c_softc *rs = R92C_PRIV(sc);
	const struct rtwn_r88e_txpwr *rt = rs->rs_txpwr;	/* nbt_wifi: no net80211 limit (ic_txpowlimit) */
	uint8_t cckpow, ofdmpow, bw20pow, htpow = 0;
	int max_mcs, ridx, group;

	/* Determine channel group. */
	group = r88e_get_power_group(sc, c);
	if (group == -1) {	/* shouldn't happen */
		device_printf(sc->sc_dev, "%s: incorrect channel\n", __func__);
		return;
	}

	/*
	 * Treat the entries in 1/2 dBm resolution where 0 = 0dBm.
	 * Apply the adjustments afterwards; assume that the vendor
	 * driver is applying offsets to make up for the actual
	 * target power in dBm.
	 */

	max_mcs = RTWN_RIDX_HT_MCS(sc->ntxchains * 8 - 1);
	KASSERT(max_mcs <= RTWN_RIDX_LEGACY_HT_COUNT, ("increase ridx limit\n"));

	/* Compute per-CCK rate Tx power. */
	for (ridx = RTWN_RIDX_CCK1; ridx <= RTWN_RIDX_CCK11; ridx++) {
		cckpow = rt->cck_tx_pwr[group];

		/*
		 * If it's CCK2 then we subtract the 9 (4.5dB?) offset
		 * and make sure we aren't going to underflow.
		 */
		if (ridx == RTWN_RIDX_CCK2 && cckpow < 9)
			cckpow = 0;
		else if (ridx == RTWN_RIDX_CCK2)
			cckpow = cckpow - 9;

		power[ridx] = cckpow;
	}

	if (group < 5)
		htpow = rt->ht40_tx_pwr[group];

	/* Compute per-OFDM rate Tx power. */
	ofdmpow = htpow + rt->ofdm_tx_pwr_diff;
	for (ridx = RTWN_RIDX_OFDM6; ridx <= RTWN_RIDX_OFDM54; ridx++)
		power[ridx] = ofdmpow;

	bw20pow = htpow + rt->bw20_tx_pwr_diff;
	for (ridx = RTWN_RIDX_HT_MCS(0); ridx <= max_mcs; ridx++)
		power[ridx] = bw20pow;

	/* Apply max limit */
	for (ridx = RTWN_RIDX_CCK1; ridx <= max_mcs; ridx++) {
		if (power[ridx] > R92C_MAX_TX_PWR)
			power[ridx] = R92C_MAX_TX_PWR;
	}
}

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

static void
r92c_set_txpower(struct rtwn_softc *sc, struct ieee80211_channel *c)
{
	uint8_t power[RTWN_RIDX_COUNT];
	int i;

	for (i = 0; i < sc->ntxchains; i++) {
		memset(power, 0, sizeof(power));
		/* Compute per-rate Tx power values. */
		r88e_get_txpower(sc, i, c, power);
		/* Write per-rate Tx power values to hardware. */
		r92c_write_txpower(sc, i, power);
	}
}

static void
r88e_set_bw20(struct rtwn_softc *sc, uint8_t chan)
{
	struct r92c_softc *rs = R92C_PRIV(sc);

	rtwn_setbits_1(sc, R92C_BWOPMODE, 0, R92C_BWOPMODE_20MHZ);

	rtwn_bb_setbits(sc, R92C_FPGA0_RFMOD, R92C_RFMOD_40MHZ, 0);
	rtwn_bb_setbits(sc, R92C_FPGA1_RFMOD, R92C_RFMOD_40MHZ, 0);

	/* Select 20MHz bandwidth. */
	r88e_rf_write(sc, 0, R92C_RF_CHNLBW,
	    (rs->rf_chnlbw[0] & ~0xfff) | chan | R88E_RF_CHNLBW_BW20);
}

static void
r92c_set_chan(struct rtwn_softc *sc, struct ieee80211_channel *c)
{
	struct r92c_softc *rs = R92C_PRIV(sc);
	unsigned int chan;
	int i;

	chan = rtwn_chan2centieee(c);

	/* Set Tx power for this new channel. */
	r92c_set_txpower(sc, c);

	for (i = 0; i < sc->nrxchains; i++) {
		r88e_rf_write(sc, i, R92C_RF_CHNLBW,
		    RW(rs->rf_chnlbw[i], R92C_RF_CHNLBW_CHNL, chan));
	}
	/* nbt_wifi: 20 MHz only (r92c_set_bw40 left out) */
	r88e_set_bw20(sc, chan);
}

/* ---- if_rtwn_rx.c, if_rtwn_tx.c, if_rtwn_cam.c ---- */

static void
rtwn_set_basicrates(struct rtwn_softc *sc, uint32_t rates)
{

	RTWN_DPRINTF(sc, RTWN_DEBUG_RA, "%s: rates 0x%08X\n", __func__, rates);

	rtwn_setbits_4(sc, R92C_RRSR, R92C_RRSR_RATE_BITMAP_M, rates);
}

static void
rtwn_set_rts_rate(struct rtwn_softc *sc, uint32_t rates)
{
	uint8_t ridx;

	/*
	 * We shouldn't set the initial RTS/CTS generation rate
	 * as the highest available rate - that may end up
	 * with trying to configure something like MCS1 RTS/CTS.
	 *
	 * Instead, choose a suitable low OFDM/CCK rate based
	 * on the basic rate bitmask.  Assume the caller
	 * has filtered out CCK modes in 5GHz.
	 */
	rates &= (1 << RTWN_RIDX_CCK1) | (1 << RTWN_RIDX_CCK55) |
	    (1 << RTWN_RIDX_CCK11) | (1 << RTWN_RIDX_OFDM6) |
	    (1 << RTWN_RIDX_OFDM9) | (1 << RTWN_RIDX_OFDM12) |
	    (1 << RTWN_RIDX_OFDM18) | (1 << RTWN_RIDX_OFDM24);
	if (rates == 0) {
		device_printf(sc->sc_dev,
		    "WARNING: no configured basic RTS rate!\n");
		return;
	}
	ridx = fls(rates) - 1;

	RTWN_DPRINTF(sc, RTWN_DEBUG_RA,
	    "%s: mask=0x%08x, ridx=%d\n",
	    __func__, rates, ridx);

	rtwn_write_1(sc, R92C_INIRTS_RATE_SEL, ridx);
}

static void
rtwn_set_multi(struct rtwn_softc *sc)
{
	uint32_t mfilt[2];

	RTWN_ASSERT_LOCKED(sc);

	/* nbt_wifi: every multicast address (mDNS, IPv6) */
	mfilt[0] = mfilt[1] = ~0;

	rtwn_write_4(sc, R92C_MAR + 0, mfilt[0]);
	rtwn_write_4(sc, R92C_MAR + 4, mfilt[1]);

	RTWN_DPRINTF(sc, RTWN_DEBUG_STATE, "%s: MC filter %08x:%08x\n",
	    __func__, mfilt[0], mfilt[1]);
}

static void
rtwn_rxfilter_update_mgt(struct rtwn_softc *sc)
{
	uint16_t filter;

	filter = 0x7f7f;
	if (sc->bcn_vaps == 0) {	/* STA and/or MONITOR mode vaps */
		filter &= ~(
		    R92C_RXFLTMAP_SUBTYPE(IEEE80211_FC0_SUBTYPE_ASSOC_REQ) |
		    R92C_RXFLTMAP_SUBTYPE(IEEE80211_FC0_SUBTYPE_REASSOC_REQ) |
		    R92C_RXFLTMAP_SUBTYPE(IEEE80211_FC0_SUBTYPE_PROBE_REQ));
	}
	if (sc->ap_vaps == sc->nvaps - sc->mon_vaps) {	/* AP vaps only */
		filter &= ~(
		    R92C_RXFLTMAP_SUBTYPE(IEEE80211_FC0_SUBTYPE_ASSOC_RESP) |
		    R92C_RXFLTMAP_SUBTYPE(IEEE80211_FC0_SUBTYPE_REASSOC_RESP));
	}
	rtwn_write_2(sc, R92C_RXFLTMAP0, filter);
}

static void
rtwn_rxfilter_set(struct rtwn_softc *sc)
{
	if (!(sc->sc_flags & RTWN_RCR_LOCKED))
		rtwn_write_4(sc, R92C_RCR, sc->rcr);
}

static void
rtwn_set_promisc(struct rtwn_softc *sc)
{
	struct rtwn_softc *ic = sc;	/* nbt_wifi: ic_promisc is in sc */
	uint32_t mask_all, mask_min;

	RTWN_ASSERT_LOCKED(sc);

	mask_all = R92C_RCR_ACF | R92C_RCR_ADF | R92C_RCR_AMF | R92C_RCR_AAP;
	mask_min = R92C_RCR_APM;

	if (sc->bcn_vaps == 0)
		mask_min |= R92C_RCR_CBSSID_BCN;
	if (sc->ap_vaps == 0)
		mask_min |= R92C_RCR_CBSSID_DATA;

	if (ic->sc_ic.ic_promisc == 0 && sc->mon_vaps == 0) {
		if (sc->bcn_vaps != 0)
			mask_all |= R92C_RCR_CBSSID_BCN;
		if (sc->ap_vaps != 0)	/* for Null data frames */
			mask_all |= R92C_RCR_CBSSID_DATA;

		sc->rcr &= ~mask_all;
		sc->rcr |= mask_min;
	} else {
		sc->rcr &= ~mask_min;
		sc->rcr |= mask_all;
	}

	/*
	 * Add FCS, to work around occasional 4 byte truncation.
	 * See the previous comment above R92C_RCR_APPFCS.
	 */
	sc->rcr |= R92C_RCR_APPFCS;

	rtwn_rxfilter_set(sc);
}

static void
rtwn_rxfilter_update(struct rtwn_softc *sc)
{

	RTWN_ASSERT_LOCKED(sc);

	/* Filter for management frames. */
	rtwn_rxfilter_update_mgt(sc);

	/* Update Rx filter. */
	rtwn_set_promisc(sc);
}

static void
rtwn_rxfilter_init(struct rtwn_softc *sc)
{

	RTWN_ASSERT_LOCKED(sc);

	/* Setup multicast filter. */
	rtwn_set_multi(sc);

	/* Reject all control frames. */
	rtwn_write_2(sc, R92C_RXFLTMAP1, 0x0000);

	/* Reject all data frames. */
	rtwn_write_2(sc, R92C_RXFLTMAP2, 0x0000);

	/* Append generic Rx filter bits. */
	sc->rcr |= R92C_RCR_AM | R92C_RCR_AB | R92C_RCR_APM |
	    R92C_RCR_HTC_LOC_CTRL | R92C_RCR_APP_PHYSTS |
	    R92C_RCR_APP_ICV | R92C_RCR_APP_MIC;

	/*
	 * Add FCS, to work around occasional 4 byte truncation
	 * with some frames.  This is more problematic on RTL8812/
	 * RTL8821 because they're also doing L3/L4 checksum offload
	 * and hardware encryption, so both are tagged as "passed"
	 * before the frame is truncated.
	 */
	sc->rcr |= R92C_RCR_APPFCS;

	/* Update dynamic Rx filter parts. */
	rtwn_rxfilter_update(sc);
}

static void
rtwn_init_cam(struct rtwn_softc *sc)
{
	/* Invalidate all CAM entries. */
	rtwn_write_4(sc, R92C_CAMCMD,
	    R92C_CAMCMD_POLLING | R92C_CAMCMD_CLR);
}

static void
rtwn_init_seccfg(struct rtwn_softc *sc)
{
	uint16_t seccfg;

	/* Select decryption / encryption flags. */
	seccfg = 0;
	switch (sc->sc_hwcrypto) {
	case RTWN_CRYPTO_SW:
		break;	/* nothing to do */
	case RTWN_CRYPTO_PAIR:
		/* NB: TXUCKEY_DEF / RXUCKEY_DEF are required for RTL8192C */
		seccfg = R92C_SECCFG_TXUCKEY_DEF | R92C_SECCFG_RXUCKEY_DEF |
		    R92C_SECCFG_TXENC_ENA | R92C_SECCFG_RXDEC_ENA |
		    R92C_SECCFG_MC_SRCH_DIS;
		break;
	case RTWN_CRYPTO_FULL:
		seccfg = R92C_SECCFG_TXUCKEY_DEF | R92C_SECCFG_RXUCKEY_DEF |
		    R92C_SECCFG_TXENC_ENA | R92C_SECCFG_RXDEC_ENA |
		    R92C_SECCFG_TXBCKEY_DEF | R92C_SECCFG_RXBCKEY_DEF;
		break;
	default:
		KASSERT(0, ("%s: case %d was not handled\n", __func__,
		    sc->sc_hwcrypto));
		break;
	}

	RTWN_DPRINTF(sc, RTWN_DEBUG_KEY, "%s: seccfg %04X, hwcrypto %d\n",
	    __func__, seccfg, sc->sc_hwcrypto);

	rtwn_write_2(sc, R92C_SECCFG, seccfg);
}

/* ---- rtl8188e/r88e_beacon.c, if_rtwn_beacon.c ---- */

static void
r88e_beacon_enable(struct rtwn_softc *sc, int id, int enable)
{

	if (enable) {
		rtwn_setbits_1(sc, R92C_MBID_NUM, 0, R88E_MBID_TXBCN_RPT(id));
		rtwn_setbits_1(sc, R92C_BCN_CTRL(id),
		    0, R92C_BCN_CTRL_EN_BCN);
	} else {
		rtwn_setbits_1(sc, R92C_MBID_NUM, R88E_MBID_TXBCN_RPT(id), 0);
		rtwn_setbits_1(sc, R92C_BCN_CTRL(id),
		    R92C_BCN_CTRL_EN_BCN, 0);
	}
}

static void
rtwn_reset_beacon_valid(struct rtwn_softc *sc, int id)
{

	KASSERT (id == 0 || id == 1, ("wrong port id %d\n", id));

	/* XXX cannot be cleared on RTL8188CE */
	rtwn_setbits_1_shift(sc, sc->bcn_status_reg[id],
	    R92C_TDECTRL_BCN_VALID, 0, 2);

	RTWN_DPRINTF(sc, RTWN_DEBUG_BEACON,
	    "%s: 'beacon valid' bit for vap %d was unset\n",
	    __func__, id);
}

static int
rtwn_check_beacon_valid(struct rtwn_softc *sc, int id)
{
	uint16_t reg;
	int ntries;

	if (id == RTWN_VAP_ID_INVALID)
		return (0);

	reg = sc->bcn_status_reg[id];
	for (ntries = 0; ntries < 10; ntries++) {
		if (rtwn_read_4(sc, reg) & R92C_TDECTRL_BCN_VALID) {
			RTWN_DPRINTF(sc, RTWN_DEBUG_BEACON,
			    "%s: beacon for vap %d was recognized\n",
			    __func__, id);
			break;
		}
		rtwn_delay(sc, sc->bcn_check_interval);
	}
	if (ntries == 10)
		return (ETIMEDOUT);

	return (0);
}

static void
rtwn_switch_bcnq(struct rtwn_softc *sc, int id)
{

	if (sc->cur_bcnq_id != id) {
		/* Wait until any previous transmit completes. */
		(void) rtwn_check_beacon_valid(sc, sc->cur_bcnq_id);

		/* Change current port. */
		/* nbt_wifi: sc_beacon_select is a no-op on the RTL8188EU */
		sc->cur_bcnq_id = id;
	}

	/* Reset 'beacon valid' bit. */
	rtwn_reset_beacon_valid(sc, id);
}

/* ---- the glue (new): rtwn_attach() / r88eu_attach(), rtwn_init(), rtwn_run(), rtwn_stop() for one hostap vap ---- */

static void
rtwn_r88eu_media_status(struct rtwn_softc *sc, int macid, int connected)
{
	r88e_set_media_status(sc, macid | (connected ? RTWN_MACID_VALID : 0));
}

/* r88eu_attach(), r88eu_attach_private(), rtwn_usb_attach_methods() and the part of rtwn_attach() before net80211:
 * the chip id, the ROM (efuse) */
static int
rtwn_r88eu_attach(struct rtwn_softc *sc)
{
	struct r92c_softc *rs;
	const uint8_t *mac = sc->sc_ic.ic_macaddr;
	uint32_t reg;
	int error;

	rs = calloc(1, sizeof(*rs));
	if (rs == NULL)
		return (ENOMEM);
	rs->rs_txpwr			= &rs->txpwr;
	rs->rf_read_delay[0]		= 10;
	rs->rf_read_delay[1]		= 100;
	rs->rf_read_delay[2]		= 10;
	sc->sc_priv			= (struct r12a_softc *)(void *)rs;

	sc->tx_agg_desc_num		= 6;
	sc->sc_flags			= RTWN_FLAG_EXT_HDR;
	sc->mac_prog			= &rtl8188e_mac[0];
	sc->mac_size			= nitems(rtl8188e_mac);
	sc->bb_prog			= &rtl8188e_bb[0];
	sc->bb_size			= nitems(rtl8188e_bb);
	sc->agc_prog			= &rtl8188e_agc[0];
	sc->agc_size			= nitems(rtl8188e_agc);
	sc->rf_prog			= &rtl8188e_rf[0];
	sc->fwname			= "rtwn-rtl8188eufw";
	sc->fwsig			= 0x88e;
	sc->fw_start_addr		= R92C_FW_START_ADDR;
	sc->page_count			= R88EU_TX_PAGE_COUNT;
	sc->pktbuf_count		= R88E_TXPKTBUF_COUNT;
	sc->ackto			= 0x40;
	sc->npubqpages			= R88EU_PUBQ_NPAGES;
	sc->page_size			= R92C_TX_PAGE_SIZE;
	sc->txdesc_len			= sizeof(struct r92cu_tx_desc);
	sc->efuse_maxlen		= R88E_EFUSE_MAX_LEN;
	sc->efuse_maplen		= R88E_EFUSE_MAP_LEN;
	sc->rx_dma_size			= R88E_RX_DMA_BUFFER_SIZE;
	sc->fwsize_limit		= R92C_MAX_FW_SIZE;
	sc->bcn_status_reg[0]		= R92C_TDECTRL;
	sc->bcn_status_reg[1]		= R92C_TDECTRL;
	sc->rcr				= 0;
	sc->ntxchains			= 1;
	sc->nrxchains			= 1;
	sc->bcn_check_interval		= 100;
	sc->sc_hwcrypto			= RTWN_CRYPTO_SW;	/* WPA2 in nbt_wifi */
	sc->cur_bcnq_id			= RTWN_VAP_ID_INVALID;
	/* one hostap vap (rtwn_vap_create: ap_vaps, bcn_vaps) */
	sc->nvaps = sc->ap_vaps = sc->bcn_vaps = 1;
	sc->mon_vaps = 0;

	/* rtwn_read_chipid() */
	reg = rtwn_read_4(sc, R92C_SYS_CFG);
	if (sc->gone)
		return (ENXIO);
	if (reg & R92C_SYS_CFG_TRP_VAUX_EN) {	/* test chip */
		device_printf(sc->sc_dev, "test chip (SYS_CFG %08x): not supported\n", reg);
		return (EOPNOTSUPP);
	}
	error = rtwn_read_rom(sc);
	if (error != 0)
		return (error);
	if ((mac[0] & 1) != 0 || (mac[0] | mac[1] | mac[2] | mac[3] | mac[4] | mac[5]) == 0) {
		device_printf(sc->sc_dev, "no MAC address in the efuse\n");
		return (EINVAL);
	}
	/* rtwn_usb_setup_endpoints(): pages for each queue */
	rtwn_usb_setup_queues(sc);
	return (0);
}

/* rtwn_init(), in the order of rtwn_r21au_init() */
static int
rtwn_r88eu_init(struct rtwn_softc *sc, struct ieee80211_channel *c)
{
	int error;

	if (!IEEE80211_IS_CHAN_2GHZ(c) || c->ic_ieee < 1 || c->ic_ieee > 13) {
		device_printf(sc->sc_dev, "channel %d: this chip has 2.4 GHz (1..13) only\n", c->ic_ieee);
		return (EINVAL);
	}
	sc->sc_flags |= RTWN_STARTED;
	sc->sc_ic.ic_curchan = c;

	/* Power on adapter. */
	error = r88eu_power_on(sc);
	if (error != 0) {
		device_printf(sc->sc_dev, "power on failed (%d)\n", error);
		return (error);
	}

	r88eu_trace(sc, "power on");
	if (r88eu_flags & R88EU_DMA_FIRST) {
		error = rtwn_dma_init(sc);
		if (error != 0)
			return (error);
	}

	/* Load 8051 microcode. */
	error = r88e_load_firmware(sc);
	if (error == 0)
		sc->sc_flags |= RTWN_FW_LOADED;
	else
		return (error);	/* nbt_wifi: no AP without it */

	/* Init firmware commands ring. */
	sc->fwcur = 0;

	/* Initialize MAC block. */
	error = rtwn_mac_init(sc);
	if (error != 0) {
		device_printf(sc->sc_dev,
		    "%s: error while initializing MAC block\n", __func__);
		return (error);
	}

	/* Initialize DMA. */
	error = rtwn_dma_init(sc);
	if (error != 0)
		return (error);

	/* Drop incorrect TX (USB). */
	rtwn_usb_drop_incorrect_tx(sc);

	/* Set info size in Rx descriptors (in 64-bit words). */
	rtwn_write_1(sc, R92C_RX_DRVINFO_SZ, R92C_RX_DRVINFO_SZ_DEF);

	/* Init interrupts. */
	r88eu_init_intr(sc);

	/* Set initial network type; MAC address of port 0. */
	rtwn_set_mode(sc, R92C_MSR_NOLINK, 0);
	rtwn_set_mode(sc, R92C_MSR_NOLINK, 1);
	error = rtwn_set_macaddr(sc, sc->sc_ic.ic_macaddr, 0);
	if (error != 0)
		return (error);

	/* Initialize Rx filter. */
	rtwn_rxfilter_init(sc);

	/* Set short/long retry limits. */
	rtwn_write_2(sc, R92C_RL,
	    SM(R92C_RL_SRL, 0x30) | SM(R92C_RL_LRL, 0x30));

	/* Initialize EDCA parameters. */
	r92c_init_edca(sc);

	rtwn_setbits_1(sc, R92C_FWHW_TXQ_CTRL, 0,
	    R92C_FWHW_TXQ_CTRL_AMPDU_RTY_NEW);
	/* Set ACK timeout. */
	rtwn_write_1(sc, R92C_ACKTO, sc->ackto);

	/* Setup aggregation. */
	r92cu_init_tx_agg(sc);
	r88eu_init_rx_agg(sc);

	/* Initialize beacon parameters. */
	rtwn_init_beacon_reg(sc);

	/* Init A-MPDU parameters: sc_init_ampdu is a no-op on the RTL8188EU */

	/* Init MACTXEN / MACRXEN after setting RxFF boundary. */
	rtwn_setbits_1(sc, R92C_CR, 0, R92C_CR_MACTXEN | R92C_CR_MACRXEN);

	/* Initialize BB/RF blocks. */
	r88eu_init_bb(sc);
	r92c_init_rf(sc);

	/* Initialize wireless band. */
	r92c_set_chan(sc, c);

	/* Clear per-station keys table. */
	rtwn_init_cam(sc);

	/* Enable decryption / encryption. */
	rtwn_init_seccfg(sc);

	/* Initialize antenna selection: sc_init_antsel is a no-op on the RTL8188EU */

	/* Enable hardware sequence numbering. */
	rtwn_write_1(sc, R92C_HWSEQ_CTRL, R92C_TX_QUEUE_ALL);

	/* Disable BAR. */
	rtwn_write_4(sc, R92C_BAR_MODE_CTRL, 0x0201ffff);

	/* NAV limit. */
	rtwn_write_1(sc, R92C_NAV_UPPER, 0);

	/* Initialize GPIO setting. */
	rtwn_setbits_1(sc, R92C_GPIO_MUXCFG, R92C_GPIO_MUXCFG_ENBT, 0);

	/* Initialize MRR. */
	rtwn_mrr_init(sc);

	/* Device-specific post initialization (with the IQ and LC calibration). */
	r88eu_post_init(sc);

	/* calibrated just now: the first temperature read is the one it holds for */
	sc->temp_started = sc->temp_lc = sc->temp_iq = 0;
	sc->temp_last = sc->temp_wait = sc->temp_iq_next = 0;

	sc->sc_flags |= RTWN_RUNNING;
	return (sc->gone ? ENXIO : 0);
}

/* rtwn_calib_cb() / rtwn_temp_calib(): every 2 s one call starts the chip's thermometer and the next one reads it. When the
 * temperature has moved, the calibrations of the start are made again: LC (the oscillator's band; 0.1 s without sending)
 * from more than 4 steps on (FreeBSD's R88E_CALIB_THRESHOLD), IQ (some 0.3 s without sending and receiving) from 8, as
 * Realtek's driver. idle: no phone is connected, so nothing is disturbed: both from 3 steps on.
 * nbt_wifi: only when two readings in a row agree, and with a phone at most every 20 s, so that a thermometer that reads
 * nonsense cannot keep on interrupting the connection. With a phone nbt_wifi also chooses the moment (idle 0: due, 2: now). */
static int
rtwn_r88eu_temp(struct rtwn_softc *sc, int idle)
{
	int temp, last, lc, iq, done = 0;

	if (!(sc->sc_flags & RTWN_RUNNING) || sc->gone)
		return (0);
	if (idle == 2) {
		idle = 0;
		temp = sc->temp_last;
		if (temp == 0 || sc->temp_lc == 0)
			return (0);
		goto calibrate;
	}
	if (sc->temp_wait > 0)
		sc->temp_wait--;
	if (!sc->temp_started) {
		r88e_temp_measure(sc);
		sc->temp_started = 1;
		return (0);
	}
	sc->temp_started = 0;
	temp = r88e_temp_read(sc);
	if (temp == 0 || temp == 0x3f || sc->gone)	/* Read failed, skip. */
		return (0);
	last = sc->temp_last;
	sc->temp_last = temp;
	if (sc->temp_lc == 0) {
		sc->temp_lc = sc->temp_iq = temp;
		return (temp);
	}
	if (abs(temp - last) > 2 || (!idle && sc->temp_wait > 0))
		return (temp);
	if (!idle)
		return (abs(temp - sc->temp_lc) > R88E_CALIB_THRESHOLD || abs(temp - sc->temp_iq) > 7 ?
		    temp | RTWN_TEMP_DUE : temp);
calibrate:
	lc = abs(temp - sc->temp_lc) > (idle ? 2 : R88E_CALIB_THRESHOLD);
	iq = abs(temp - sc->temp_iq) > (idle ? 2 : 7);
	/* with a phone not both at once: the music bridges 0.3 s without the radio, not always 0.4 s; the other one follows */
	if (!idle && lc && iq) {
		if (sc->temp_iq_next)
			lc = 0;
		else
			iq = 0;
	}
	if (lc) {
		r92c_lc_calib(sc);
		sc->temp_lc = temp;
		done |= RTWN_TEMP_LC;
	}
	if (iq) {
		r88e_iq_calib(sc);
		sc->temp_iq = temp;
		done |= RTWN_TEMP_IQ;
	}
	if (done != 0) {
		sc->temp_iq_next = done == RTWN_TEMP_LC;
		sc->temp_wait = abs(temp - sc->temp_lc) > R88E_CALIB_THRESHOLD || abs(temp - sc->temp_iq) > 7 ?
		    2 : 10;	/* of 2 s */
	}
	return (temp | done);
}

/* The settings that stay as rtwn_r88eu_init() and rtwn_r88eu_run_ap() leave them (new, not from FreeBSD): something else that
 * resets the stick (BMW's media launcher does, a dip of the supply at the engine's start might) would leave an access point
 * that half works. Which of them really stay is not known from a running chip: one that differs at the first look, 2 s after
 * the start, or that had to be put back three times is not looked at any more. */
static const struct {
	uint16_t reg;
	uint8_t len;
} r88eu_kept[] = {
	{ R92C_SYS_FUNC_EN, 2 },		/* BB, RF, the CPU on */
	{ R92C_RF_CTRL, 1 },
	{ R92C_CR, 3 },				/* DMA, MAC Tx / Rx; the access point's mode (MSR) */
	{ R92C_PBP, 1 },
	{ R92C_TRXDMA_CTRL, 2 },		/* queues to pipes, Rx aggregation */
	{ R92C_TRXFF_BNDY, 4 },
	{ R92C_RXDMA_AGG_PG_TH, 2 },
	{ R92C_USB_SPECIAL_OPTION, 1 },
	{ R92C_BCN_INTERVAL(0), 2 },
	{ R92C_RL, 2 },
	{ R92C_RCR, 4 },
	{ R92C_BSSID(0), 4 },
	{ R92C_RXFLTMAP1, 2 },
	{ R92C_RXFLTMAP2, 2 },
	{ R92C_FPGA0_RFMOD, 4 },
	{ R92C_OFDM0_AGCCORE1(0), 4 },
};
static uint32_t r88eu_kept_val[nitems(r88eu_kept)];
static uint8_t r88eu_kept_back[nitems(r88eu_kept)];	/* times put back; 3: not looked at */
static int r88eu_kept_looks;				/* since the start */
static unsigned r88eu_dma_errors;

static int
rtwn_r88eu_check(struct rtwn_softc *sc, int start)
{
	uint32_t now[nitems(r88eu_kept)], v;
	int i, changed = 0;

	if (!(sc->sc_flags & RTWN_RUNNING) || sc->gone)
		return (0);
	for (i = 0; i < nitems(r88eu_kept); i++) {
		uint8_t b[4] = { 0, 0, 0, 0 };

		if (rtwn_usb_read_region_1(sc, r88eu_kept[i].reg, b, r88eu_kept[i].len) != 0) {
			if (sc->gone)
				return (0);
			device_printf(sc->sc_dev, "the chip's registers cannot be read\n");
			return (-1);
		}
		now[i] = le32dec(b);
		if (start) {
			r88eu_kept_val[i] = now[i];
			r88eu_kept_back[i] = 0;
		} else if (now[i] != r88eu_kept_val[i] && r88eu_kept_back[i] < 3)
			changed++;
	}
	if (start) {
		r88eu_kept_looks = 0;
		return (0);
	}
	/* errors of the chip's DMA: cleared, as Realtek's driver does. A sending that stands still is seen by nbt_wifi */
	for (i = 0; i < 2; i++) {
		const uint16_t reg = i ? R92C_RXDMA_STATUS : R92C_TXDMA_STATUS;

		v = rtwn_read_4(sc, reg);
		if (v != 0 && !sc->gone) {
			if (r88eu_dma_errors++ < 20)
				device_printf(sc->sc_dev, "%s error %08x\n", i ? "RXDMA" : "TXDMA", v);
			rtwn_write_4(sc, reg, v);
		}
	}
	if (r88eu_kept_looks++ == 0) {
		for (i = 0; i < nitems(r88eu_kept); i++)
			if (now[i] != r88eu_kept_val[i] && changed <= 3) {
				device_printf(sc->sc_dev, "register %04x is %x after %x: it changes by itself\n",
				    r88eu_kept[i].reg, now[i], r88eu_kept_val[i]);
				r88eu_kept_back[i] = 3;
			}
		if (changed <= 3)
			return (0);
	}
	if (changed == 0 || sc->gone)
		return (0);
	for (i = 0; i < nitems(r88eu_kept); i++) {
		if (now[i] == r88eu_kept_val[i] || r88eu_kept_back[i] >= 3)
			continue;
		device_printf(sc->sc_dev, "register %04x is %x instead of %x\n", r88eu_kept[i].reg, now[i],
		    r88eu_kept_val[i]);
		if (changed <= 3) {
			uint8_t b[4];
			int k;

			for (k = 0; k < 4; k++)
				b[k] = r88eu_kept_val[i] >> 8 * k;
			rtwn_usb_write_region_1(sc, r88eu_kept[i].reg, b, r88eu_kept[i].len);
			r88eu_kept_back[i]++;
		}
	}
	return (changed <= 3 ? changed : -1);	/* more: the chip was reset */
}

/* rtwn_run() for IEEE80211_M_HOSTAP, as rtwn_r21au_run_ap(); the calibration was done in rtwn_r88eu_init() */
static int
rtwn_r88eu_run_ap(struct rtwn_softc *sc, const uint8_t bssid[6], uint16_t intval)
{
	uint32_t basicrates;

	/* Set media status to 'Associated'. */
	rtwn_set_mode(sc, R92C_MSR_AP, 0);

	/* Set AssocID. */
	rtwn_write_2(sc, R92C_BCN_PSR_RPT, 0xc000 | 0);

	/* Set BSSID. */
	rtwn_set_bssid(sc, bssid, 0);

	/* Set beacon interval. */
	rtwn_write_2(sc, R92C_BCN_INTERVAL(0), intval);

	/* Enable Rx of BAR control frames. */
	rtwn_write_2(sc, R92C_RXFLTMAP1,
	    1 << (IEEE80211_FC0_SUBTYPE_BAR >>
	    IEEE80211_FC0_SUBTYPE_SHIFT));

	/* Enable Rx of data frames. */
	rtwn_write_2(sc, R92C_RXFLTMAP2, 0xffff);

	/* Flush all AC queues. */
	rtwn_write_1(sc, R92C_TXPAUSE, 0);

	/* rtwn_newassoc() for the bss node: macid 0 (this chip sends nothing for a macid without a link) */
	r88e_set_media_status(sc, 0 | RTWN_MACID_VALID);

	/* rtwn_tsf_sync_enable(): reset TSF, enable beaconing */
	rtwn_write_1(sc, R92C_DUAL_TSF_RST, R92C_DUAL_TSF_RESET(0));
	r88e_beacon_enable(sc, 0, 1);

	/* Set ACK preamble type. */
	rtwn_set_ack_preamble(sc);

	/* Set basic rates mask (rtwn_calc_basicrates: 11g). */
	basicrates = ((1 << RTWN_RIDX_CCK1) | (1 << RTWN_RIDX_CCK2) |
	    (1 << RTWN_RIDX_CCK55) | (1 << RTWN_RIDX_CCK11)) &
	    R92C_RRSR_RATE_MASK_2GHZ;
	rtwn_set_basicrates(sc, basicrates);
	rtwn_set_rts_rate(sc, basicrates);

	return (sc->gone ? ENXIO : 0);
}

static void
rtwn_r88eu_beacon_enable(struct rtwn_softc *sc, int on)
{
	r88e_beacon_enable(sc, 0, on);
}

/* rtwn_usb_tx_start(): pktlen, offset, OWN (r92cu_set_tx_desc_own) and the USB checksum (r92cu_tx_checksum) */
static void
r88eu_tx_finish(struct rtwn_softc *sc, uint8_t *buf, int len)
{
	struct rtwn_tx_desc_common *common = (struct rtwn_tx_desc_common *)buf;
	uint16_t sum = 0;
	int i;

	common->pktlen = htole16(len);
	common->offset = sc->txdesc_len;
	common->flags0 |= RTWN_FLAGS0_OWN;
	common->txdw7.usb_checksum = 0;
	for (i = 0; i < 32 / 2; i++)
		sum ^= le16dec(buf + 2 * i);
	common->txdw7.usb_checksum = htole16(sum);
}

/* rtwn_setup_beacon() / rtwn_tx_beacon_check(): the descriptor of r92c_beacon_init(), sent on the first pipe */
static int
rtwn_r88eu_beacon(struct rtwn_softc *sc, const uint8_t *frame, int len, int is5ghz)
{
	uint8_t buf[RTWN_TX_DESC_SIZE + 512] __attribute__((aligned(4)));
	struct r92c_tx_desc *txd = (struct r92c_tx_desc *)buf;
	int ntries, error = 0;

	(void)is5ghz;
	if (len > 512 - 4)
		return (EINVAL);
	memset(buf, 0, sc->txdesc_len);
	/* NB: there is no need to setup HWSEQ_EN bit; QSEL_BEACON already implies it. */
	txd->flags0 |= R92C_FLAGS0_BMCAST | R92C_FLAGS0_FSG | R92C_FLAGS0_LSG;
	txd->txdw1 |= htole32(
	    SM(R92C_TXDW1_QSEL, R92C_TXDW1_QSEL_BEACON) |
	    SM(R92C_TXDW1_RAID, R92C_RAID_11B));
	txd->txdw1 |= htole32(SM(R88E_TXDW1_MACID, 0));
	txd->txdw4 |= htole32(R92C_TXDW4_DRVRATE);
	txd->txdw4 |= htole32(SM(R92C_TXDW4_PORT_ID, 0));
	txd->txdw5 |= htole32(SM(R92C_TXDW5_DATARATE, RTWN_RIDX_CCK1));
	r88eu_tx_finish(sc, buf, len);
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

/* r92c_fill_tx_desc() (data, tid 0, no A-MPDU, a driver rate) / r92c_fill_tx_desc_raw() (management). The frame is
 * already behind the descriptor: a QoS frame gets its sequence number here, in the descriptor and in its header (the
 * chip numbers the others itself; CCMP leaves the number out of what it protects). A transfer that would end on a USB
 * packet's boundary needs a zero-length packet after it (FreeBSD: force_short_xfer); as in Realtek's own driver, the
 * frame is moved by 8 bytes instead (PKTOFF). Returns the bytes to send. */
static int
rtwn_r88eu_tx_desc(struct rtwn_softc *sc, uint8_t *buf, int len, int mgmt, int mcast, uint8_t ridx, int short_gi)
{
	struct r92c_softc *rs = R92C_PRIV(sc);
	struct r92c_tx_desc *txd = (struct r92c_tx_desc *)buf;
	uint8_t *wh = buf + sc->txdesc_len;
	const int qos = len >= 26 && (wh[0] & 0x8c) == 0x88;	/* IEEE80211_IS_QOSDATA */
	const int report = mgmt == RTWN_TX_REPORT;
	uint8_t raid, qsel;
	int macid, pad = 0;

	if (report)
		mgmt = 0;

	memset(buf, 0, sc->txdesc_len);
	txd->flags0 |= R92C_FLAGS0_LSG | R92C_FLAGS0_FSG;
	if (qos)
		txd->txdw4 |= htole32(R92C_TXDW4_QOS);
	if (mcast) {
		txd->flags0 |= R92C_FLAGS0_BMCAST;
		macid = RTWN_MACID_BC;
		qsel = R92C_TXDW1_QSEL_MGNT;
	} else {
		txd->txdw5 |= htole32(R92C_TXDW5_RTY_LMT_ENA);
		/* nbt_wifi: 12 tries for data, some 40 ms with the growing wait between them. What did not arrive is known
		 * from the report, and goes out again (wifi_ap.c). 48 tries instead were tried (F31, 2026-12-24): 0.2 s a
		 * frame, so a phone away for some seconds filled the chip, and it was taken for one that hangs. */
		txd->txdw5 |= htole32(SM(R92C_TXDW5_RTY_LMT, mgmt ? 7 : 12));
		if (mgmt) {
			macid = RTWN_MACID_BC;
			qsel = R92C_TXDW1_QSEL_MGNT;
		} else {
			macid = 2;	/* rtwn_newassoc(): the first station (0: the bss node, 1: RTWN_MACID_BC) */
			qsel = R92C_TXDW1_QSEL_BE;	/* tid 0 */
			txd->txdw2 |= htole32(R88E_TXDW2_AGGBK);
			if (report) {
				txd->txdw2 |= htole32(R92C_TXDW2_CCX_RPT);
				/* 12 bits for the driver, which the report gives back (sw0, sw1 in Realtek's headers) */
				((struct r92cu_tx_desc *)buf)->pad = htole16(sc->tx_tag & 0xfff);
			}
			if (RTWN_RATE_IS_HT(ridx) && short_gi)
				txd->txdw5 |= htole32(R92C_TXDW5_SGI);
		}
	}
	txd->txdw1 |= htole32(SM(R92C_TXDW1_QSEL, qsel));
	txd->txdw1 |= htole32(SM(R88E_TXDW1_MACID, macid));

	/* r92c_fill_tx_desc_datarate() */
	txd->txdw5 |= htole32(SM(R92C_TXDW5_DATARATE, ridx));
	txd->txdw4 |= htole32(R92C_TXDW4_DRVRATE);
	/* Data rate fallback limit (max). */
	txd->txdw5 |= htole32(SM(R92C_TXDW5_DATARATE_FB_LMT, 0x1f));
	txd->txdw4 |= htole32(SM(R92C_TXDW4_PORT_ID, 0));

	/* r92c_tx_raid() */
	raid = mcast || !RTWN_RATE_IS_HT(ridx) ? R92C_RAID_11BG : R92C_RAID_11BGN;
	txd->txdw1 |= htole32(SM(R92C_TXDW1_RAID, raid));

	if (!qos) {
		/* Use HW sequence numbering for non-QoS frames. */
		txd->txdseq |= htole16(R88E_TXDSEQ_HWSEQ_EN);
	} else {
		const uint16_t seqno = rs->qos_seq++ & 0xfff;

		wh[22] = (uint8_t)((wh[22] & 0x0f) | (seqno & 0x0f) << 4);
		wh[23] = (uint8_t)(seqno >> 4);
		/* Set sequence number. */
		txd->txdseq |= htole16(seqno);
	}
	if ((sc->txdesc_len + len) % 512 == 0) {
		memmove(wh + 8, wh, len);
		memset(wh, 0, 8);
		txd->txdw1 |= htole32(SM(R92C_TXDW1_PKTOFF, 1));	/* unit: 8 bytes */
		pad = 8;
	}
	r88eu_tx_finish(sc, buf, len);
	return (sc->txdesc_len + pad + len);
}

/* ---- rtl8188e/r88e_rx.c ---- */
static int8_t
r88e_get_rssi_cck(struct rtwn_softc *sc, const void *physt)
{
	const struct r88e_rx_phystat *phy = (const struct r88e_rx_phystat *)physt;
	int8_t lna_idx, vga_idx, rssi;

	lna_idx = (phy->agc_rpt & 0xe0) >> 5;
	vga_idx = (phy->agc_rpt & 0x1f);
	rssi = 6 - 2 * vga_idx;

	switch (lna_idx) {
	case 7:
		if (vga_idx > 27)
			rssi = -100 + 6;
		else
			rssi += -100 + 2 * 27;
		break;
	case 6:
		rssi += -48 + 2 * 2;
		break;
	case 5:
		rssi += -42 + 2 * 7;
		break;
	case 4:
		rssi += -36 + 2 * 7;
		break;
	case 3:
		rssi += -24 + 2 * 7;
		break;
	case 2:
		rssi += -6 + 2 * 5;
		if (sc->sc_flags & RTWN_FLAG_CCK_HIPWR)
			rssi -= 6;
		break;
	case 1:
		rssi += 8;
		break;
	case 0:
		rssi += 14;
		break;
	}

	return (rssi);
}

/* rtwn_rxeof() / rtwn_rx_common() for one frame of an Rx transfer, as rtwn_r21au_rx_next(); a report
 * (r88e_classify_intr) is skipped */
static const uint8_t *
rtwn_r88eu_rx_next(struct rtwn_softc *sc, const uint8_t *buf, int len, int *used, int *flen, int *rssi, int *c2h)
{
	const struct r92c_rx_stat *stat = (const struct r92c_rx_stat *)buf;
	uint32_t rxdw0, rxdw3;
	int totlen, pktlen, infosz, shift;

	*used = len;
	*flen = 0;
	*rssi = 0;
	*c2h = 0;
	sc->rpt_ok = -1;
	sc->rx_dbm = 0;
	if (len < (int)sizeof(*stat))
		return (NULL);
	rxdw0 = le32toh(stat->rxdw0);
	rxdw3 = le32toh(stat->rxdw3);
	pktlen = MS(rxdw0, RTWN_RXDW0_PKTLEN);
	sc->rx_rate = MS(rxdw3, R92C_RXDW3_RATE);
	if (MS(rxdw3, R88E_RXDW3_RPT) != R88E_RXDW3_RPT_RX) {
		*c2h = 1;
		/* r88e_ratectl_tx_complete(). FreeBSD takes the whole transfer as the report; Realtek's driver
		 * (recvbuf2recvframe()) finds them among the frames of a transfer, 8 bytes each and nothing before them */
		if (MS(rxdw3, R88E_RXDW3_RPT) == R88E_RXDW3_RPT_TX1 && len >= (int)(sizeof(*stat) + 8)) {
			const struct r88e_tx_rpt_ccx *rpt = (const struct r88e_tx_rpt_ccx *)(buf + sizeof(*stat));

			sc->rpt_ok = (rpt->rptb1 & R88E_RPTB1_PKT_OK) != 0;
			sc->rpt_tries = MS(rpt->rptb2, R88E_RPTB2_RETRY_CNT) + 1;
			sc->rpt_rate = rpt->final_rate & 0x3f;
			sc->rpt_tag = (rpt->rptb6 & 0x0f) << 8 | rpt->rptb7;
			if (len > 128)
				*used = 128;	/* r92cu_align_rx() */
		}
		return (NULL);
	}
	if (pktlen == 0)
		return (NULL);
	infosz = MS(rxdw0, RTWN_RXDW0_INFOSZ) * 8;
	shift = MS(rxdw0, RTWN_RXDW0_SHIFT);
	totlen = sizeof(*stat) + infosz + pktlen;
	if (totlen > len)
		return (NULL);	/* fragmented over two transfers: dropped */
	*used = roundup2(totlen, 128);	/* r92cu_align_rx() */
	if (rxdw0 & (RTWN_RXDW0_CRCERR | RTWN_RXDW0_ICVERR))
		return (NULL);
	if (infosz >= 8 && (rxdw0 & RTWN_RXDW0_PHYST) &&
	    !RTWN_RATE_IS_CCK(MS(rxdw3, R92C_RXDW3_RATE))) {
		/* r88e_get_rssi_ofdm(): sig_qual, the PHY status' fifth byte */
		*rssi = ((buf[sizeof(*stat) + 4] >> 1) & 0x7f) - 110;
		sc->rx_dbm = *rssi;
		if (infosz >= (int)sizeof(struct r88e_rx_phystat) && RTWN_RATE_IS_HT(MS(rxdw3, R92C_RXDW3_RATE))) {
			const struct r88e_rx_phystat *phy = (const struct r88e_rx_phystat *)(buf + sizeof(*stat));

			sc->phy.n++;
			sc->phy.evm += (int8_t)phy->stream_rxevm[0];
			sc->phy.snr += (int8_t)phy->path_rxsnr[0];
			sc->phy.cfo += (int8_t)phy->path_cfotail[0];
			sc->phy.mcs += MS(rxdw3, R92C_RXDW3_RATE) - RTWN_RIDX_HT_MCS_SHIFT;
		}
	}
	if (infosz >= (int)sizeof(struct r88e_rx_phystat) && (rxdw0 & RTWN_RXDW0_PHYST) && RTWN_RATE_IS_CCK(sc->rx_rate))
		sc->rx_dbm = r88e_get_rssi_cck(sc, buf + sizeof(*stat));
	pktlen -= shift;
	if (sc->rcr & R92C_RCR_APPFCS)
		pktlen -= 4;	/* IEEE80211_CRC_LEN */
	if (pktlen < 10)
		return (NULL);
	*flen = pktlen;
	return (buf + sizeof(*stat) + infosz + shift);
}

/* rtwn_stop() */
static void
rtwn_r88eu_stop(struct rtwn_softc *sc)
{
	if (!(sc->sc_flags & RTWN_STARTED))
		return;
	sc->sc_flags &= ~(RTWN_STARTED | RTWN_RUNNING | RTWN_FW_LOADED);
	sc->fwver = 0;
	sc->cur_bcnq_id = RTWN_VAP_ID_INVALID;
	if (!sc->gone)
		r88eu_power_off(sc);
}

/* nbt_wifi: the chip counts what it receives (register 0x0664: which counter in bits 28-31, its value in the low ones);
 * Realtek's driver reads number 10 on this chip as the frames its full receive memory could not take */
#define R88EU_RXERR_RPT		0x0664
static unsigned
rtwn_r88eu_heard(struct rtwn_softc *sc, int what)
{
	if (!(sc->sc_flags & RTWN_RUNNING) || sc->gone)
		return (0);
	rtwn_write_4(sc, R88EU_RXERR_RPT, (uint32_t)what << 28);
	return (rtwn_read_4(sc, R88EU_RXERR_RPT) & 0xffff);
}

/* nbt_wifi: the gain the reception of a frame begins with (new, not from FreeBSD, which leaves it at 0x20 for good: made for a
 * weak access point far away). Realtek's driver moves it with the strength of the weakest station and with what it takes for
 * frames and are none. When it is chosen is nbt_wifi's (gain_tick()) */
static void
rtwn_r88eu_gain(struct rtwn_softc *sc, int gain)
{
	int i;
	uint32_t v = R88EU_AGCCORE1;

	if (!(sc->sc_flags & RTWN_RUNNING) || sc->gone)
		return;
	for (i = 0; i < nitems(r88eu_kept) && r88eu_kept[i].reg != R92C_OFDM0_AGCCORE1(0); i++)
		;
	if (i < nitems(r88eu_kept) && r88eu_kept_val[i] != 0)	/* as rtwn_r88eu_check() read it at the start */
		v = r88eu_kept_val[i];
	v = RW(v, R92C_OFDM0_AGCCORE1_GAIN, gain);
	rtwn_bb_write(sc, R92C_OFDM0_AGCCORE1(0), v);
	if (i < nitems(r88eu_kept))
		r88eu_kept_val[i] = v;	/* so rtwn_r88eu_check() leaves it */
}

const struct rtwn_chip RTWN_R88EU = {
	rtwn_r88eu_attach, rtwn_r88eu_init, rtwn_r88eu_run_ap, rtwn_r88eu_beacon, rtwn_r88eu_beacon_enable,
	rtwn_r88eu_stop, rtwn_r88eu_media_status, rtwn_r88eu_tx_desc, rtwn_r88eu_rx_next,
	rtwn_r88eu_temp, rtwn_r88eu_check, rtwn_r88eu_heard, rtwn_r88eu_gain
};
