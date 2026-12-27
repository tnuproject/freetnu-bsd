/* SPDX-License-Identifier: BSD-3-Clause AND BSD-2-Clause AND ISC */
/*
 * Realtek RTL8192EE (2.4 GHz, 802.11n, two antennas, PCIe) for rtw88.
 *
 * rtw88 does not have this chip. Its bus is the one that rtw88's pci.c serves
 * (rings of buffer descriptors), its firmware talks like those of the RTL8812A
 * and RTL8723B, and the MAC and baseband are of the family of rtw8723x.c. What
 * is only so in this chip is here.
 *
 * The description of the chip and the way to fill it in follow rtw8723b.c:
 * Copyright(c) Realtek Corporation, Luka Gejak, Michael Straube
 *
 * Power, channel, access to the radio and signal strength follow FreeBSD's
 * rtwn(4), rtl8192e/ and rtl8188e/r88e_rx.c:
 * Copyright (c) 2014, 2017 Kevin Lo <kevlo@FreeBSD.org>
 * Copyright (c) 2015-2016 Andriy Voskoboinyk <avos@FreeBSD.org>
 *
 * The tables of initial values and the measurements of the radio are those of
 * OpenBSD's rtwn(4):
 * Copyright (c) 2010 Damien Bergamini <damien.bergamini@free.fr>
 * Copyright (c) 2015 Stefan Sperling <stsp@openbsd.org>
 * Copyright (c) 2016 Nathanial Sloss <nathanialsloss@yahoo.com.au>
 */
#include <linux/module.h>
#include <linux/pci.h>
#include "../../rtw88/main.h"
#include "../../rtw88/coex.h"
#include "../../rtw88/debug.h"
#include "../../rtw88/mac.h"
#include "../../rtw88/pci.h"
#include "../../rtw88/phy.h"
#include "../../rtw88/reg.h"
#include "../../rtw88/rx.h"
#include "../../rtw88/efuse.h"
#include "../../rtw88/rtw8723x.h"
#include "rtw8192e_table.h"

#define MAC(reg, cmd, mask, value) \
	{ (reg), RTW_PWR_CUT_ALL_MSK, RTW_PWR_INTF_PCI_MSK, RTW_PWR_ADDR_MAC, RTW_PWR_CMD_ ## cmd, (mask), (value) }
#define END { 0xffff, RTW_PWR_CUT_ALL_MSK, RTW_PWR_INTF_ALL_MSK, 0, RTW_PWR_CMD_END, 0, 0 }

static const struct rtw_pwr_seq_cmd power_on_8192e[] = {
	/* the clock for a crystal of 40 MHz */
	MAC(0x0028, WRITE, BIT(2), 0),
	MAC(0x0078, WRITE, BIT(7), 0),
	MAC(0x0079, WRITE, BIT(0) | BIT(1), 0),
	MAC(0x0028, WRITE, BIT(6), 0),
	MAC(0x007a, WRITE, BIT(5), 0),
	/* no power-down by a pin, no low power by software, not suspended */
	MAC(0x0005, WRITE, BIT(7), 0),
	MAC(0x0005, WRITE, BIT(2), 0),
	MAC(0x0005, WRITE, BIT(3) | BIT(4), 0),
	MAC(0x0006, POLLING, BIT(1), BIT(1)),		/* power is good */
	MAC(0x0006, WRITE, BIT(0), BIT(0)),		/* WLON out of reset */
	MAC(0x0005, WRITE, BIT(0), BIT(0)),		/* the MAC on, and wait */
	MAC(0x0005, POLLING, BIT(0), 0),
	MAC(0x0301, WRITE, 0xff, 0),			/* the queues run */
	MAC(0x0078, WRITE, 0xff, 0x2a),
	MAC(0x0079, WRITE, 0xff, 0),
	MAC(0x0028, WRITE, 0xff, 0x83),
	END
};

static const struct rtw_pwr_seq_cmd power_off_8192e[] = {
	MAC(0x0301, WRITE, 0xff, 0xff),			/* the queues stop */
	MAC(0x0522, WRITE, 0xff, 0xff),			/* nothing more goes out */
	MAC(0x05f8, POLLING, 0xff, 0),
	MAC(0x05f9, POLLING, 0xff, 0),
	MAC(0x05fa, POLLING, 0xff, 0),
	MAC(0x05fb, POLLING, 0xff, 0),
	MAC(0x0002, WRITE, BIT(0), 0),			/* the baseband */
	{ 1, RTW_PWR_CUT_ALL_MSK, RTW_PWR_INTF_PCI_MSK, RTW_PWR_ADDR_MAC, RTW_PWR_CMD_DELAY, 0, RTW_PWR_DELAY_US },
	MAC(0x0002, WRITE, BIT(1), 0),
	MAC(0x0100, WRITE, 0xff, 0x03),			/* the MAC but its DMA */
	MAC(0x0101, WRITE, BIT(1), 0),
	MAC(0x0553, WRITE, BIT(5), BIT(5)),
	MAC(0x001f, WRITE, 0xff, 0),			/* the radio */
	MAC(0x004e, WRITE, BIT(7), 0),
	MAC(0x0005, WRITE, BIT(1), BIT(1)),		/* the MAC off, and wait */
	MAC(0x0005, POLLING, BIT(1), 0),
	MAC(0x0005, WRITE, BIT(2), BIT(2)),
	MAC(0x0005, WRITE, BIT(3) | BIT(4), BIT(3) | BIT(4)),
	END
};

static const struct rtw_pwr_seq_cmd * const card_enable_flow_8192e[] = { power_on_8192e, NULL };
static const struct rtw_pwr_seq_cmd * const card_disable_flow_8192e[] = { power_off_8192e, NULL };

/* ---- the radio ---- */

/* The baseband may not talk to the radio while the driver does. */
static bool
rtw8192e_write_rf(struct rtw_dev *rtwdev, enum rtw_rf_path path, u32 addr, u32 mask, u32 data)
{
	bool ok;

	rtw_write32_clr(rtwdev, REG_BB_PWR_SAV5_11N, BIT(17));
	ok = rtw_phy_write_rf_reg_sipi(rtwdev, path, addr, mask, data);
	rtw_write32_set(rtwdev, REG_BB_PWR_SAV5_11N, BIT(17));
	return (ok);
}

static void
radio_table(struct rtw_dev *rtwdev, u8 path)
{
	const struct r92c_rf_prog *t = &rtl8192e_rf_prog[path];
	u32 env = path ? BIT(20) : BIT(4), was = rtw_read32(rtwdev, REG_FPGA0_XA_RF_SW_CTRL) & env;
	u32 oe = path ? REG_FPGA0_XB_RF_INT_OE : REG_FPGA0_XA_RF_INT_OE;
	u32 hssi_2 = path ? REG_FPGA0_XB_HSSI_PARM2 : REG_FPGA0_XA_HSSI_PARM2;
	int i;

	rtw_write32_set(rtwdev, oe, BIT(20));
	udelay(1);
	rtw_write32_set(rtwdev, oe, BIT(4));
	udelay(1);
	rtw_write32_clr(rtwdev, hssi_2, HSSI_3WIRE_ADDR_LEN);
	udelay(1);
	rtw_write32_clr(rtwdev, hssi_2, HSSI_3WIRE_DATA_LEN);
	udelay(1);
	for (i = 0; i < t->count; i++) {
		if (t->regs[i] == 0xfe) {		/* not a register: it needs a moment here */
			drm_msleep(50);
			continue;
		}
		rtw_write_rf(rtwdev, path, t->regs[i], RFREG_MASK, t->vals[i]);
		udelay(5);
	}
	rtw_write32_mask(rtwdev, REG_FPGA0_XA_RF_SW_CTRL, env, was ? 1 : 0);
}

static void
rtw8192e_phy_set_param(struct rtw_dev *rtwdev)
{
	struct rtw_dm_info *dm_info = &rtwdev->dm_info;
	u8 cap = rtwdev->efuse.crystal_cap & 0x3f, fuse = 0xff, path;
	int i;

	for (i = 0; i < ARRAY_SIZE(rtl8192eu_mac); i++)
		rtw_write8(rtwdev, rtl8192eu_mac[i].reg, rtl8192eu_mac[i].val);

	/* the baseband and the way to the radio out of reset */
	rtw_write16_set(rtwdev, REG_SYS_FUNC_EN, BIT_FEN_EN_25_1 | BIT_FEN_BB_GLB_RST | BIT_FEN_BB_RSTB);
	rtw_write8(rtwdev, REG_RF_CTRL, BIT_RF_EN | BIT_RF_RSTB | BIT_RF_SDM_RSTB);
	rtw_write8(rtwdev, REG_SYS_FUNC_EN, BIT_FEN_PPLL | BIT_FEN_PCIEA | BIT_FEN_DIO_PCIE |
	    BIT_FEN_BB_GLB_RST | BIT_FEN_BB_RSTB);
	fsleep(1000);
	for (i = 0; i < rtl8192eu_bb_prog.count; i++) {
		rtw_write32(rtwdev, rtl8192eu_bb_prog.regs[i], rtl8192eu_bb_prog.vals[i]);
		udelay(1);
	}
	for (i = 0; i < rtl8192eu_bb_prog.agccount; i++) {
		rtw_write32(rtwdev, REG_AGCRSSI, rtl8192eu_bb_prog.agcvals[i]);
		udelay(1);
	}
	rtw_write32(rtwdev, REG_OFDM0_XAAGC1, 0x00040022);
	udelay(1);
	rtw_write32(rtwdev, REG_OFDM0_XAAGC1, 0x00040020);
	udelay(1);
	rtw_write32_mask(rtwdev, REG_AFE_CTRL3, GENMASK(23, 12), cap | cap << 6);
	rtw_write32(rtwdev, REG_AFE_CTRL1, 0x000f81fb);

	for (path = RF_PATH_A; path < rtwdev->hal.rf_path_num; path++)
		radio_table(rtwdev, path);
	for (path = RF_PATH_A; path < rtwdev->hal.rf_path_num; path++)
		rtw_write_rf(rtwdev, path, RF_CFGCH, RFCFGCH_BW_MASK, 3);	/* 20 MHz */
	rtw_write_rf(rtwdev, RF_PATH_A, 0xb1, RFREG_MASK, 0x54418);
	/* parts whose amplifier was not measured in the factory want more bias */
	if (rtw_read8_physical_efuse(rtwdev, 0x1fa, &fuse) == 0) {
		for (path = RF_PATH_A; path < rtwdev->hal.rf_path_num; path++) {
			if (!(fuse & BIT(path)))
				rtw_write_rf(rtwdev, path, 0x15, 0xf, 5);
		}
	}
	rtw_write32_set(rtwdev, REG_FPGA0_RFMOD, BIT_CCKEN | BIT_OFDMEN);

	/* pages of 256 bytes to the air, 128 from it */
	rtw_write8(rtwdev, REG_PBP, 0x31);
	rtw_write32(rtwdev, REG_MAR, 0xffffffff);
	rtw_write32(rtwdev, REG_MAR + 4, 0xffffffff);

	/* rates: which answer, which are tried after a failure, and how often */
	dm_info->rrsr_val_init = 0xfff;
	rtw_write32_mask(rtwdev, REG_RRSR, 0xfffff, dm_info->rrsr_val_init);
	rtw_write32(rtwdev, REG_DARFRC, 0x01000000);
	rtw_write32(rtwdev, REG_DARFRCH, 0x07060504);
	rtw_write32(rtwdev, REG_DARFRCH + 4, 0x01000000);
	rtw_write32(rtwdev, REG_RARFRCH, 0x07060504);
	rtw_write32(rtwdev, REG_ARFR0, 0x00000010);
	rtw_write32(rtwdev, REG_ARFRH0, 0x3e0ff000);
	rtw_write32(rtwdev, REG_ARFR1_V1, 0x00000010);
	rtw_write32(rtwdev, REG_ARFRH1_V1, 0x000ff000);
	rtw_write16(rtwdev, REG_RETRY_LIMIT, 0x0707);

	/* the times between frames */
	rtw_write16(rtwdev, REG_SPEC_SIFS, 0x100a);
	rtw_write16(rtwdev, REG_MAC_SPEC_SIFS, 0x100a);
	rtw_write16(rtwdev, REG_SIFS, 0x100a);
	rtw_write16(rtwdev, REG_SIFS + 2, 0x100a);
	rtw_write8(rtwdev, REG_SLOT, 9);
	rtw_write8(rtwdev, REG_PIFS, 0);
	rtw_write8(rtwdev, REG_ACKTO, 0x40);
	rtw_write16(rtwdev, REG_NAV_PROT_LEN, 0x0040);
	rtw_write8(rtwdev, REG_NAV_UPPER, 0xeb);	/* 30 ms in steps of 128 us */
	rtw_write16(rtwdev, REG_PROT_MODE_CTRL, 0x08ff);
	rtw_write32(rtwdev, REG_FAST_EDCA_CTRL, 0x03086666);

	/* beacons */
	rtw_write16(rtwdev, REG_ATIMWND, 2);
	rtw_write8(rtwdev, REG_BCN_MAX_ERR, 0xff);
	rtw_write8(rtwdev, REG_TBTT_PROHIBIT + 1, 0xff);
	rtw_write8(rtwdev, REG_BCNDMATIM, 2);
	rtw_write16(rtwdev, REG_BCNTCFG, 0x660f);

	/* many frames in one */
	rtw_write32(rtwdev, REG_BAR_MODE_CTRL, 0x0201ffff);
	rtw_write8(rtwdev, REG_AGGR_BREAK_TIME, 0x16);
	rtw_write8(rtwdev, REG_SINGLE_AMPDU_CTRL, BIT_EN_SINGLE_APMDU);
	rtw_write8(rtwdev, REG_RX_PKT_LIMIT, 0x20);
	rtw_write16(rtwdev, REG_MAX_AGGR_NUM, 0x1717);
	rtw_write8_clr(rtwdev, REG_QUEUE_CTRL, BIT(3));	/* RTS as wide as the data */

	/* numbers from the card, a report for each frame, answers to management frames */
	rtw_write8(rtwdev, REG_HWSEQ_CTRL, 0xff);
	rtw_write16(rtwdev, REG_FWHW_TXQ_CTRL, 0x1f80);
	rtw_write32(rtwdev, 0x04fc, 0);
	rtw_write8_set(rtwdev, REG_CR, BIT_MACTXEN | BIT_MACRXEN);

	rtw_phy_init(rtwdev);

	for (path = RF_PATH_A; path < rtwdev->hal.rf_path_num; path++)
		ewma_thermal_init(&dm_info->avg_thermal[path]);
	dm_info->pwr_trk_triggered = false;
	dm_info->thermal_meter_k = dm_info->thermal_meter_lck = rtwdev->efuse.thermal_meter_k;
	rtw8723x_lck(rtwdev);
}

static void
rtw8192e_set_channel(struct rtw_dev *rtwdev, u8 channel, u8 bw, u8 primary)
{
	bool wide = bw == RTW_CHANNEL_WIDTH_40, upper = primary == RTW_SC_20_UPPER;
	u32 rf = rtw_read_rf(rtwdev, RF_PATH_A, RF_CFGCH, RFREG_MASK);
	u8 path;

	rf = (rf & ~(RFCFGCH_CHANNEL_MASK | RFCFGCH_BW_MASK)) | channel | (wide ? RFCFGCH_BW_40M : RFCFGCH_BW_20M);
	for (path = RF_PATH_A; path < rtwdev->hal.rf_path_num; path++)
		rtw_write_rf(rtwdev, path, RF_CFGCH, RFREG_MASK, rf);

	rtw_set_channel_mac(rtwdev, channel, bw, primary);

	rtw_write32_mask(rtwdev, REG_FPGA0_RFMOD, BIT_MASK_RFMOD, wide);
	rtw_write32_mask(rtwdev, REG_FPGA1_RFMOD, BIT_MASK_RFMOD, wide);
	if (wide) {
		/* in which half the first 20 MHz are */
		rtw_write32_mask(rtwdev, REG_CCK0_SYS, BIT_CCK_SIDE_BAND, upper ? 1 : 0);
		rtw_write32_mask(rtwdev, REG_OFDM_FA_RSTD_11N, 0xc00, upper ? 2 : 1);
		rtw_write32_mask(rtwdev, REG_BB_PWR_SAV5_11N, GENMASK(27, 26), upper ? 1 : 2);
	} else {
		rtw_write32_mask(rtwdev, REG_OFDM0_TX_PSD_NOISE, GENMASK(31, 30), 0);
	}
}

/* ---- how strong: to the air, and from it ---- */

#define POWER(reg, first) \
	[first] = { (reg), 0x000000ff }, [(first) + 1] = { (reg), 0x0000ff00 }, \
	[(first) + 2] = { (reg), 0x00ff0000 }, [(first) + 3] = { (reg), 0xff000000 }

static const struct rtw_hw_reg tx_power[2][DESC_RATEMCS15 + 1] = {
	[RF_PATH_A] = {
		[DESC_RATE1M] = { 0xe08, 0x0000ff00 }, [DESC_RATE2M] = { 0x86c, 0x0000ff00 },
		[DESC_RATE5_5M] = { 0x86c, 0x00ff0000 }, [DESC_RATE11M] = { 0x86c, 0xff000000 },
		POWER(0xe00, DESC_RATE6M), POWER(0xe04, DESC_RATE24M),
		POWER(0xe10, DESC_RATEMCS0), POWER(0xe14, DESC_RATEMCS4),
		POWER(0xe18, DESC_RATEMCS8), POWER(0xe1c, DESC_RATEMCS12),
	},
	[RF_PATH_B] = {
		[DESC_RATE1M] = { 0x838, 0x0000ff00 }, [DESC_RATE2M] = { 0x838, 0x00ff0000 },
		[DESC_RATE5_5M] = { 0x838, 0xff000000 }, [DESC_RATE11M] = { 0x86c, 0x000000ff },
		POWER(0x830, DESC_RATE6M), POWER(0x834, DESC_RATE24M),
		POWER(0x83c, DESC_RATEMCS0), POWER(0x848, DESC_RATEMCS4),
		POWER(0x84c, DESC_RATEMCS8), POWER(0x868, DESC_RATEMCS12),
	},
};

static void
rtw8192e_set_tx_power_index(struct rtw_dev *rtwdev)
{
	struct rtw_hal *hal = &rtwdev->hal;
	int path, rs, i;

	for (path = 0; path < hal->rf_path_num; path++) {
		for (rs = 0; rs <= RTW_RATE_SECTION_HT_2S; rs++) {
			for (i = 0; i < rtw_rate_size[rs]; i++) {
				u8 rate = rtw_rate_section[rs][i];
				const struct rtw_hw_reg *r = &tx_power[path][rate];

				rtw_write32_mask(rtwdev, r->addr, r->mask, hal->tx_pwr_tbl[path][rate]);
			}
		}
	}
}

static void
rtw8192e_query_phy_status(struct rtw_dev *rtwdev, u8 *raw, struct rtw_rx_pkt_stat *pkt_stat)
{
	static const s8 lna_gain[8] = { 20, 14, 10, -4, -16, -22, -38, -40 };
	struct phy_status_8723x *st = (struct phy_status_8723x *)raw;
	struct rtw_dm_info *dm_info = &rtwdev->dm_info;
	u8 paths = rtwdev->hal.rf_path_num, path;

	/* it does not say on which channel the frame came */
	pkt_stat->channel_invalid = true;

	if (pkt_stat->rate <= DESC_RATE11M) {
		u8 lna = u8_get_bits(st->cck_agc_rpt_ofdm_cfosho_a, 0xe0), vga = u8_get_bits(st->cck_agc_rpt_ofdm_cfosho_a, 0x1f);
		int power = lna == 7 && vga > 27 ? -84 : 10 + lna_gain[lna] - 2 * vga;

		pkt_stat->bw = RTW_CHANNEL_WIDTH_20;
		pkt_stat->rx_power[RF_PATH_A] = power;
		pkt_stat->rssi = rtw_phy_rf_power_2_rssi(pkt_stat->rx_power, 1);
		pkt_stat->signal_power = max(power, -120);
		dm_info->rssi[RF_PATH_A] = pkt_stat->rssi;
		return;
	}
	for (path = 0; path < paths; path++) {
		pkt_stat->rx_power[path] = (st->path_agc[path].gain & 0x3f) * 2 - 110;
		dm_info->rssi[path] = rtw_phy_rf_power_2_rssi(&pkt_stat->rx_power[path], 1);
		pkt_stat->rx_snr[path] = (s8)st->path_rxsnr[path] / 2;
		dm_info->rx_snr[path] = pkt_stat->rx_snr[path] >> 1;
		pkt_stat->cfo_tail[path] = st->path_cfotail[path];
		dm_info->cfo_tail[path] = (pkt_stat->cfo_tail[path] * 5) >> 1;
		pkt_stat->rx_evm[path] = st->stream_rxevm[path];
		dm_info->rx_evm_dbm[path] = clamp_t(s8, -pkt_stat->rx_evm[path] >> 1, 0, 64) & 0x3f;
	}
	pkt_stat->rssi = rtw_phy_rf_power_2_rssi(pkt_stat->rx_power, paths);
	pkt_stat->signal_power = (st->cck_sig_qual_ofdm_pwdb_all >> 1) - 110;
	dm_info->curr_rx_rate = pkt_stat->rate;
}

/* ---- the measurements ---- */

/* What a path adds to the two halves of its signal (I and Q), as the card measures it: X and Y, for sending and receiving. */
struct iq { u16 tx[2], rx[2]; bool tx_ok, rx_ok; };

static void
iq_measure(struct rtw_dev *rtwdev, u8 path, struct iq *r)
{
	u32 st, at = path * 0x20;

	rtw_write32(rtwdev, REG_FPGA0_IQK_11N, 0x80800000);
	rtw_write32(rtwdev, REG_TXIQK_11N, 0x01007c00);
	rtw_write32(rtwdev, REG_RXIQK_11N, 0x01004800);
	/* the tones: this path's, and the other one's, which is silent */
	rtw_write32(rtwdev, REG_TXIQK_TONE_A_11N, path ? 0x38008c1c : 0x18008c1c);
	rtw_write32(rtwdev, REG_RXIQK_TONE_A_11N, 0x38008c1c);
	rtw_write32(rtwdev, REG_TX_IQK_TONE_B, path ? 0x18008c1c : 0x38008c1c);
	rtw_write32(rtwdev, REG_RX_IQK_TONE_B, 0x38008c1c);
	rtw_write32(rtwdev, path ? REG_TXIQK_PI_B : REG_TXIQK_PI_A_11N, 0x82140303);
	rtw_write32(rtwdev, path ? REG_RXIQK_PI_B : REG_RXIQK_PI_A_11N, 0x68160000);
	rtw_write32(rtwdev, REG_IQK_AGC_RSP_11N, 0x00462911);
	/* one shot */
	rtw_write32(rtwdev, REG_IQK_AGC_PTS_11N, path ? 0xfa000000 : 0xf9000000);
	rtw_write32(rtwdev, REG_IQK_AGC_PTS_11N, 0xf8000000);
	fsleep(10 * 1000);

	st = rtw_read32(rtwdev, REG_IQK_RES_RY);
	r->tx[0] = rtw_read32_mask(rtwdev, REG_IQK_RES_TX + at, BIT_MASK_RES_TX);
	r->tx[1] = rtw_read32_mask(rtwdev, REG_IQK_RES_TY + at, BIT_MASK_RES_TY);
	r->rx[0] = rtw_read32_mask(rtwdev, REG_IQK_RES_RX + at, BIT_MASK_RES_RX);
	r->rx[1] = rtw_read32_mask(rtwdev, REG_IQK_RES_RY + at, BIT_MASK_RES_RY);
	r->tx_ok = !(st & (BIT_IQK_TX_FAIL << 3 * path)) && r->tx[0] != IQK_TX_X_ERR && r->tx[1] != IQK_TX_Y_ERR;
	r->rx_ok = r->tx_ok && !(st & (BIT_IQK_RX_FAIL << 3 * path)) && r->rx[0] != IQK_RX_X_ERR && r->rx[1] != IQK_RX_Y_ERR;
	rtw_write32(rtwdev, REG_FPGA0_IQK_11N, 0);
}

static bool
iq_same(const u16 a[2], const u16 b[2])
{
	return (abs(iqkxy_to_s32(a[0]) - iqkxy_to_s32(b[0])) <= MAX_TOLERANCE &&
	    abs(iqkxy_to_s32(a[1]) - iqkxy_to_s32(b[1])) <= MAX_TOLERANCE);
}

static void
iq_correct_tx(struct rtw_dev *rtwdev, u8 path, const u16 tx[2])
{
	u32 reg = path ? REG_OFDM_0_XB_TX_IQ_IMBALANCE : REG_OFDM_0_XA_TX_IQ_IMBALANCE;
	u32 c_high = path ? REG_TXIQK_MATRIXB_LSB2_11N : REG_TXIQK_MATRIXA_LSB2_11N;
	s32 d = rtw_read32_mask(rtwdev, reg, BIT_MASK_TXIQ_ELM_D), a, c, a_ext, c_ext;

	a = iqk_mult(iqkxy_to_s32(tx[0]), d, &a_ext);
	c = iqk_mult(iqkxy_to_s32(tx[1]), d, &c_ext);
	rtw_write32_mask(rtwdev, reg, BIT_MASK_TXIQ_ELM_A, a & 0x3ff);
	rtw_write32_mask(rtwdev, reg, BIT_MASK_TXIQ_ELM_C, BIT_SET_TXIQ_ELM_C2(c));
	rtw_write32_mask(rtwdev, c_high, MASKH4BITS, BIT_SET_TXIQ_ELM_C1(c));
	rtw_write32_mask(rtwdev, REG_OFDM_0_ECCA_THRESHOLD, path ? BIT(27) : BIT(31), a_ext);
	rtw_write32_mask(rtwdev, REG_OFDM_0_ECCA_THRESHOLD, path ? BIT(25) : BIT(29), c_ext);
}

static void
iq_correct_rx(struct rtw_dev *rtwdev, u8 path, const u16 rx[2])
{
	u32 reg = REG_A_RXIQI + 8 * path;

	rtw_write32_mask(rtwdev, reg, BIT_MASK_RXIQ_S1_X, rx[0]);
	rtw_write32_mask(rtwdev, reg, BIT_MASK_RXIQ_S1_Y1, BIT_SET_RXIQ_S1_Y1(rx[1]));
	if (path)
		rtw_write32_mask(rtwdev, REG_AGCRSSI, 0xf000, BIT_SET_RXIQ_S1_Y2(rx[1]));
	else
		rtw_write32_mask(rtwdev, REG_RXIQK_MATRIX_LSB_11N, BIT_MASK_RXIQ_S1_Y2, BIT_SET_RXIQ_S1_Y2(rx[1]));
}

/*
 * Measured until two results in a row are the same, three times at most; what
 * never is stays as the tables have it.
 */
static void
rtw8192e_phy_calibration(struct rtw_dev *rtwdev)
{
	struct rtw8723x_iqk_backup_regs saved;
	struct iq was = {}, is = {};
	int i, n;
	u8 path;

	memset(&saved, 0, sizeof(saved));
	rtw8723x_lck(rtwdev);
	rtw8723x_iqk_backup_regs(rtwdev, &saved);
	for (path = 0; path < rtwdev->hal.rf_path_num; path++) {
		bool tx = false, rx = false;

		for (i = 0; i < RTW8723X_IQK_ADDA_REG_NUM; i++)
			rtw_write32(rtwdev, rtw8723x_common.iqk_adda_regs[i], 0x0fc01616);
		rtw_write8(rtwdev, REG_TXPAUSE, 0xff);
		rtw_write8_clr(rtwdev, REG_BCN_CTRL, BIT_EN_BCN_FUNCTION);
		rtw_write8_clr(rtwdev, REG_BCN_CTRL + 1, BIT_EN_BCN_FUNCTION);
		rtw_write8_clr(rtwdev, 0x40, BIT(5));
		rtw_write32_set(rtwdev, REG_CCK_ANT_SEL_11N, 0x0f000000);
		rtw_write32(rtwdev, REG_BB_RX_PATH_11N, 0x03a05600);
		rtw_write32(rtwdev, REG_TRMUX_11N, 0x000800e4);
		rtw_write32(rtwdev, REG_BB_PWR_SAV1_11N, 0x22208200);
		rtw_write32_set(rtwdev, REG_FPGA0_XA_RF_SW_CTRL, BIT(10) | BIT(26));
		rtw_write32_set(rtwdev, REG_FPGA0_XA_RF_INT_OE, BIT(10));
		rtw_write32_set(rtwdev, REG_FPGA0_XB_RF_INT_OE, BIT(10));
		rtw_write32(rtwdev, 0x0b68, 0x00080000);
		rtw_write32(rtwdev, 0x0b6c, 0x00080000);

		for (n = 0; n < 3 && !(tx && rx); n++) {
			iq_measure(rtwdev, path, &is);
			if (n > 0) {
				tx = is.tx_ok && was.tx_ok && iq_same(is.tx, was.tx);
				rx = is.rx_ok && was.rx_ok && iq_same(is.rx, was.rx);
			}
			was = is;
		}
		rtw_dbg(rtwdev, RTW_DBG_RFK, "iqk: path %d: tx %x %x%s, rx %x %x%s\n", path,
		    is.tx[0], is.tx[1], tx ? "" : " (not used)", is.rx[0], is.rx[1], rx ? "" : " (not used)");
		rtw8723x_iqk_restore_regs(rtwdev, &saved);
		if (tx)
			iq_correct_tx(rtwdev, path, is.tx);
		if (rx)
			iq_correct_rx(rtwdev, path, is.rx);
	}
	rtwdev->dm_info.iqk.done = true;
}

/* It gets warmer: measured again when it is no longer what it was. */
static void
rtw8192e_pwr_track(struct rtw_dev *rtwdev)
{
	struct rtw_dm_info *dm_info = &rtwdev->dm_info;

	if (!dm_info->pwr_trk_triggered) {
		rtw_write_rf(rtwdev, RF_PATH_A, RF_T_METER, GENMASK(17, 16), 3);
		dm_info->pwr_trk_triggered = true;
		return;
	}
	dm_info->pwr_trk_triggered = false;
	rtw_phy_pwrtrack_avg(rtwdev, rtw_read_rf(rtwdev, RF_PATH_A, RF_T_METER, 0xfc00), RF_PATH_A);
	if (rtw_phy_pwrtrack_need_iqk(rtwdev)) {
		dm_info->thermal_meter_lck = dm_info->thermal_meter_k;
		rtw8192e_phy_calibration(rtwdev);
	} else if (rtw_phy_pwrtrack_need_lck(rtwdev)) {
		rtw8723x_lck(rtwdev);
	}
}

/* ---- the chip, for rtw88 ---- */

static int
rtw8192e_read_efuse(struct rtw_dev *rtwdev, u8 *log_map)
{
	struct rtw_efuse *efuse = &rtwdev->efuse;
	int ret = rtw8723x_read_efuse(rtwdev, log_map);

	/* there is no Bluetooth in it that would share the antennas */
	efuse->rf_board_option &= 0x1f;
	efuse->bt_setting = 0;
	/* its firmware does not tell what it can */
	efuse->hw_cap.nss = efuse->hw_cap.ant_num = rtwdev->hal.rf_path_num;
	efuse->hw_cap.bw = BIT(RTW_CHANNEL_WIDTH_20) | BIT(RTW_CHANNEL_WIDTH_40);
	return (ret);
}

static void rtw8192e_coex_init(struct rtw_dev *rtwdev) { }
static void rtw8192e_coex_gnt_fix(struct rtw_dev *rtwdev) { }
static void rtw8192e_coex_gnt_debug(struct rtw_dev *rtwdev) { }
static void rtw8192e_coex_rfe_type(struct rtw_dev *rtwdev) { }
static void rtw8192e_coex_tx_power(struct rtw_dev *rtwdev, u8 wl_pwr) { }
static void rtw8192e_coex_rx_gain(struct rtw_dev *rtwdev, bool low_gain) { }

static const struct rtw_chip_ops rtw8192e_ops = {
	.power_on = rtw_power_on,
	.power_off = rtw_power_off,
	.mac_init = rtw8723x_mac_init,
	.mac_postinit = rtw8723x_mac_postinit,
	.phy_set_param = rtw8192e_phy_set_param,
	.read_efuse = rtw8192e_read_efuse,
	.query_phy_status = rtw8192e_query_phy_status,
	.set_channel = rtw8192e_set_channel,
	.read_rf = rtw_phy_read_rf_sipi,
	.write_rf = rtw8192e_write_rf,
	.cfg_ldo25 = rtw8723x_cfg_ldo25,
	.efuse_grant = rtw8723x_efuse_grant,
	.false_alarm_statistics = rtw8723x_false_alarm_statistics,
	.set_tx_power_index = rtw8192e_set_tx_power_index,
	.phy_calibration = rtw8192e_phy_calibration,
	.cck_pd_set = rtw_phy_cck_pd_set,
	.pwr_track = rtw8192e_pwr_track,
	.coex_set_init = rtw8192e_coex_init,
	.coex_set_gnt_fix = rtw8192e_coex_gnt_fix,
	.coex_set_gnt_debug = rtw8192e_coex_gnt_debug,
	.coex_set_rfe_type = rtw8192e_coex_rfe_type,
	.coex_set_wl_tx_power = rtw8192e_coex_tx_power,
	.coex_set_wl_rx_gain = rtw8192e_coex_rx_gain,
};

/* {high, normal, low, extra, gap}, in pages of 256 bytes; the rest is for all */
static const struct rtw_page_table page_table_8192e[] = { {}, { 8, 0, 8, 0, 1 } };

/* which of them voice, video, best effort, background, management and high take */
static const struct rtw_rqpn rqpn_table_8192e[] = {
	{},
	{ RTW_DMA_MAPPING_HIGH, RTW_DMA_MAPPING_NORMAL, RTW_DMA_MAPPING_LOW,
	  RTW_DMA_MAPPING_LOW, RTW_DMA_MAPPING_HIGH, RTW_DMA_MAPPING_HIGH },
};

static const struct rtw_hw_reg dig_8192e[] = {
	[0] = { .addr = REG_OFDM0_XAAGC1, .mask = 0x7f },
	[1] = { .addr = REG_OFDM0_XBAGC1, .mask = 0x7f },
};

/* Every rate as strong as its row in the card's fuses says: there is no table of countries with a free licence. */
static void no_table(struct rtw_dev *rtwdev, const struct rtw_table *tbl) { }
static const struct rtw_table no_tbl = { .parse = no_table };
static const struct rtw_rfe_def rfe_defs_8192e[] = { [0] = { .phy_pg_tbl = &no_tbl, .txpwr_lmt_tbl = &no_tbl } };
static const struct rtw_intf_phy_para_table no_phy_para = {};

static const u8 rssi_step_8192e[] = { 101, 101, 101, 101 };
static const struct coex_rf_para rf_para_8192e[] = { { 0, 0, false, 7 } };

static struct rtw_chip_info rtw8192e_hw_spec = {
	.ops = &rtw8192e_ops,
	.id = RTW_CHIP_TYPE_8192E,
	.fw_name = "rtlwifi/rtl8192eu_nic.bin",
	.wlan_cpu = RTW_WCPU_8051,
	.tx_pkt_desc_sz = 40,
	.tx_buf_desc_sz = 16,
	.rx_pkt_desc_sz = 24,
	.rx_buf_desc_sz = 8,
	.phy_efuse_size = 512,
	.log_efuse_size = 512,
	.ptct_efuse_size = 15,
	.txff_size = 65536,
	.rxff_size = 0x3d80,
	.rsvd_drv_pg_num = 8,
	.page_size = 256,
	.txgi_factor = 1,
	.is_pwr_by_rate_dec = true,
	.max_power_index = 0x3f,
	.band = RTW_BAND_2G,
	.dig_min = 0x20,
	.ht_supported = true,
	.sys_func_en = 0xfd,
	.pwr_on_seq = card_enable_flow_8192e,
	.pwr_off_seq = card_disable_flow_8192e,
	.page_table = page_table_8192e,
	.rqpn_table = rqpn_table_8192e,
	.prioq_addrs = &rtw8723x_common.prioq_addrs,
	.intf_table = &no_phy_para,
	.dig = dig_8192e,
	.rf_sipi_addr = { 0x840, 0x844 },
	.rf_sipi_read_addr = rtw8723x_common.rf_sipi_addr,
	.rfe_defs = rfe_defs_8192e,
	.rfe_defs_size = ARRAY_SIZE(rfe_defs_8192e),
	.c2h_ra_report_size = 4,
	.old_datarate_fb_limit = true,
	.iqk_threshold = 8,
	.lck_threshold = 8,
	.ampdu_density = IEEE80211_HT_MPDU_DENSITY_16,
	.max_scan_ie_len = IEEE80211_MAX_DATA_LEN,
	.pstdma_type = COEX_PSTDMA_FORCE_LPSOFF,
	.bt_rssi_type = COEX_BTRSSI_RATIO,
	.ant_isolation = 15,
	.rssi_tolerance = 2,
	.wl_rssi_step = rssi_step_8192e,
	.bt_rssi_step = rssi_step_8192e,
	.wl_rf_para_num = ARRAY_SIZE(rf_para_8192e),
	.wl_rf_para_tx = rf_para_8192e,
	.wl_rf_para_rx = rf_para_8192e,
};

/* The firmware made for this card, if somebody has put it there; else that of the same chip on USB. */
static int
rtw8192e_probe(struct pci_dev *pdev, const struct pci_device_id *id)
{
	static const char own[] = "rtlwifi/rtl8192eefw.bin";
	const struct firmware *fw;

	if (firmware_request_nowarn(&fw, own, &pdev->dev) == 0) {
		release_firmware(fw);
		rtw8192e_hw_spec.fw_name = own;
	}
	return (rtw_pci_probe(pdev, id));
}

static const struct pci_device_id rtw8192e_ids[] = {
	{ PCI_DEVICE(PCI_VENDOR_ID_REALTEK, 0x818b), .driver_data = (kernel_ulong_t)&rtw8192e_hw_spec },
	{}
};
MODULE_DEVICE_TABLE(pci, rtw8192e_ids);

static struct pci_driver rtw8192e_driver = {
	.name = "wlan",
	.id_table = rtw8192e_ids,
	.probe = rtw8192e_probe,
	.remove = rtw_pci_remove,
	.driver.pm = &rtw_pm_ops,
	.shutdown = rtw_pci_shutdown,
	.err_handler = &rtw_pci_err_handler,
};
module_pci_driver(rtw8192e_driver);
