/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * What the RTL8192FU (rtw8192f.c) and the RTL8188GU (rtw8710b.c) have in
 * common: two chips of 802.11n behind USB that rtw88 does not have. Which
 * registers there are and what they want is known from Realtek's own driver
 * and Linux's rtl8xxxu; the code is ours.
 */
#include <linux/module.h>
#include <linux/usb.h>
#include "n11.h"

/* {high, normal, low, extra, gap}, in pages of 256 bytes; the rest is for all */
const struct rtw_page_table n11_usb_page_table[5] = { {}, {}, { 12, 2, 2, 0, 1 }, { 12, 2, 2, 0, 1 }, { 12, 2, 2, 0, 1 } };

/* which of them voice, video, best effort, background, management and high take, with 2, 3 and 4 pipes */
const struct rtw_rqpn n11_usb_rqpn_table[5] = {
	{}, {},
	{ RTW_DMA_MAPPING_HIGH, RTW_DMA_MAPPING_HIGH, RTW_DMA_MAPPING_NORMAL,
	  RTW_DMA_MAPPING_NORMAL, RTW_DMA_MAPPING_HIGH, RTW_DMA_MAPPING_HIGH },
	{ RTW_DMA_MAPPING_HIGH, RTW_DMA_MAPPING_NORMAL, RTW_DMA_MAPPING_LOW,
	  RTW_DMA_MAPPING_LOW, RTW_DMA_MAPPING_HIGH, RTW_DMA_MAPPING_HIGH },
	{ RTW_DMA_MAPPING_HIGH, RTW_DMA_MAPPING_NORMAL, RTW_DMA_MAPPING_LOW,
	  RTW_DMA_MAPPING_LOW, RTW_DMA_MAPPING_HIGH, RTW_DMA_MAPPING_HIGH },
};

const struct rtw_hw_reg n11_dig[2] = {
	[0] = { .addr = REG_OFDM0_XAAGC1, .mask = 0x7f },
	[1] = { .addr = REG_OFDM0_XBAGC1, .mask = 0x7f },
};

void n11_no_ldo25(struct rtw_dev *rtwdev, bool on) { }

void
n11_fill_radio(struct rtw_dev *rtwdev, u8 path, const struct n11_reg *t, int n)
{
	int i;

	for (i = 0; i < n; i++) {
		switch (t[i].reg) {		/* 0xf9 and on are not registers: it needs a moment here */
		case 0xfe: drm_msleep(50); continue;
		case 0xfd: mdelay(5); continue;
		case 0xfc: mdelay(1); continue;
		case 0xfb: udelay(50); continue;
		case 0xfa: udelay(5); continue;
		case 0xf9: udelay(1); continue;
		}
		rtw_write_rf(rtwdev, path, t[i].reg, RFREG_MASK, t[i].val);
		udelay(1);
	}
}

/* The tables are in: the MAC, and how many frames may be one. */
void
n11_usb_settings(struct rtw_dev *rtwdev, u8 ampdu_time, u16 aggregates, u8 us)
{
	rtw_write8(rtwdev, REG_PBP, 0x22);			/* pages of 256 bytes, both ways */
	n11_settings(rtwdev);
	rtw_write8(rtwdev, 0x02bc, 0);				/* no early mode */
	rtw_write8(rtwdev, REG_RXDMA_MODE, BIT_DMA_MODE |
	    FIELD_PREP_CONST(BIT_MASK_AGG_BURST_NUM, AGG_BURST_NUM) | FIELD_PREP_CONST(BIT_MASK_AGG_BURST_SIZE, 1));
	rtw_write8(rtwdev, REG_RX_PKT_LIMIT, 0x18);
	rtw_write16(rtwdev, REG_MAX_AGGR_NUM, aggregates);
	rtw_write8(rtwdev, REG_AMPDU_MAX_TIME, ampdu_time);
	rtw_write32(rtwdev, 0x0458, 0xffffffff);		/* how long they may get: as they like */
	rtw_write8(rtwdev, 0x055c, us);				/* a microsecond, in ticks */
	rtw_write8(rtwdev, 0x0638, us);
	rtw_write32(rtwdev, 0x04c0, 0x04000400);		/* a frame is tried for 256 ms */
	rtw_write8(rtwdev, 0x01cc, 0x0f);			/* the firmware's four mailboxes are empty */
	rtw_write16_set(rtwdev, REG_TXDMA_OFFSET_CHK, BIT_DROP_DATA_EN);
	/* one frame in each transfer from the card */
	rtw_write8_clr(rtwdev, REG_TXDMA_PQ_MAP, BIT_RXDMA_AGG_EN);
	rtw_write32_clr(rtwdev, REG_RXDMA_AGG_PG_TH, BIT(31) | 0xff0f);
	rtw_write8(rtwdev, REG_RF_CTRL, BIT_RF_EN | BIT_RF_RSTB | BIT_RF_SDM_RSTB);

	rtwdev->own_new_agc = rtw_read32_mask(rtwdev, 0x0a9c, BIT(17));
	rtw_phy_init(rtwdev);
}

/* ---- how strong a frame came ---- */

void
n11_query_phy_status(struct rtw_dev *rtwdev, u8 *raw, struct rtw_rx_pkt_stat *pkt_stat)
{
	struct rtw_dm_info *dm_info = &rtwdev->dm_info;
	u8 page = raw[0] & 0xf, paths = rtwdev->hal.rf_path_num, path;

	/* it does not say on which channel the frame came */
	pkt_stat->channel_invalid = true;
	pkt_stat->bw = RTW_CHANNEL_WIDTH_20;
	if (page == 0) {					/* 1 to 11 Mbit/s */
		u8 lna = raw[13] >> 5 | (raw[14] >> 7) << 3, vga = raw[13] & 0x1f;
		s8 gain = rtwdev->chip->own_lna ? rtwdev->chip->own_lna[lna] : 0;
		int power = rtwdev->own_new_agc ? raw[1] - 110 : gain - 2 * vga;

		pkt_stat->rx_power[RF_PATH_A] = clamp(power, -120, 0);
		pkt_stat->rssi = rtw_phy_rf_power_2_rssi(pkt_stat->rx_power, 1);
		pkt_stat->signal_power = pkt_stat->rx_power[RF_PATH_A];
		dm_info->rssi[RF_PATH_A] = pkt_stat->rssi;
		return;
	}
	if (page > 2)
		return;
	pkt_stat->signal_power = -120;
	for (path = 0; path < paths; path++) {
		pkt_stat->rx_power[path] = max(raw[1 + path] - 110, -120);
		pkt_stat->signal_power = max(pkt_stat->signal_power, pkt_stat->rx_power[path]);
		dm_info->rssi[path] = rtw_phy_rf_power_2_rssi(&pkt_stat->rx_power[path], 1);
		if (page != 1)
			continue;
		pkt_stat->rx_evm[path] = raw[16 + path];
		pkt_stat->cfo_tail[path] = raw[20 + path];
		pkt_stat->rx_snr[path] = raw[24 + path];
		dm_info->rx_snr[path] = pkt_stat->rx_snr[path] >> 1;
		dm_info->cfo_tail[path] = (pkt_stat->cfo_tail[path] * 5) >> 1;
		dm_info->rx_evm_dbm[path] = clamp_t(s8, -pkt_stat->rx_evm[path] >> 1, 0, 64) & 0x3f;
	}
	pkt_stat->rssi = rtw_phy_rf_power_2_rssi(pkt_stat->rx_power, paths);
	if (page == 1 && (raw[15] >> 4 & 3) != 0) {
		u8 part = pkt_stat->rate < DESC_RATEMCS0 ? raw[5] & 0xf : raw[5] >> 4;

		if (part != 1 && part != 2)
			pkt_stat->bw = RTW_CHANNEL_WIDTH_40;
	}
	dm_info->curr_rx_rate = pkt_stat->rate;
}

/* ---- the measurements ---- */

/* The baseband does nothing but measure, or not any more. */
void
n11_iq_on(struct rtw_dev *rtwdev, bool on)
{
	rtw_write32_mask(rtwdev, REG_FPGA0_IQK_11N, BIT_MASK_IQK_MOD, on ? EN_IQK : RST_IQK);
}

/* What was measured last, if it is worth something. The signs of failure of path B are three bits further up. */
bool
n11_iq_result(struct rtw_dev *rtwdev, u8 path, bool rx, u16 r[2])
{
	u32 st = rtw_read32(rtwdev, REG_IQK_RES_RY), at = path * 0x20;

	if (rx) {
		r[0] = rtw_read32_mask(rtwdev, REG_IQK_RES_RX + at, BIT_MASK_RES_RX);
		r[1] = rtw_read32_mask(rtwdev, REG_IQK_RES_RY + at, BIT_MASK_RES_RY);
		return (!(st & BIT_IQK_RX_FAIL << 3 * path) && r[0] != IQK_RX_X_ERR && r[1] != IQK_RX_Y_ERR);
	}
	r[0] = rtw_read32_mask(rtwdev, REG_IQK_RES_TX + at, BIT_MASK_RES_TX);
	r[1] = rtw_read32_mask(rtwdev, REG_IQK_RES_TY + at, BIT_MASK_RES_TY);
	return (!(st & BIT_IQK_TX_FAIL << 3 * path) && r[0] != IQK_TX_X_ERR && r[1] != IQK_TX_Y_ERR);
}

/* As rtw8192e_phy_calibration: until two in a row are the same, three times at most; else as the tables have it. */
void
n11_calibrate(struct rtw_dev *rtwdev, void (*measure)(struct rtw_dev *, u8, struct n11_iq *))
{
	u8 path;
	int n;

	for (path = 0; path < rtwdev->hal.rf_path_num; path++) {
		struct n11_iq was = {}, is = {};
		bool tx = false, rx = false;

		for (n = 0; n < 3 && !(tx && rx); n++) {
			memset(&is, 0, sizeof(is));
			measure(rtwdev, path, &is);
			if (n > 0) {
				tx = is.tx_ok && was.tx_ok && n11_iq_same(is.tx, was.tx);
				rx = is.rx_ok && was.rx_ok && n11_iq_same(is.rx, was.rx);
			}
			was = is;
		}
		rtw_dbg(rtwdev, RTW_DBG_RFK, "iqk: path %d: tx %x %x%s, rx %x %x%s\n", path,
		    is.tx[0], is.tx[1], tx ? "" : " (not used)", is.rx[0], is.rx[1], rx ? "" : " (not used)");
		if (tx)
			n11_iq_correct_tx(rtwdev, path, is.tx);
		if (rx)
			n11_iq_correct_rx(rtwdev, path, is.rx);
	}
	rtwdev->dm_info.iqk.done = true;
}

/* It gets warmer: measured again when it is no longer what it was. */
void
n11_pwr_track(struct rtw_dev *rtwdev)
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
		rtwdev->chip->ops->phy_calibration(rtwdev);
	} else if (rtw_phy_pwrtrack_need_lck(rtwdev)) {
		rtw8723x_lck(rtwdev);
	}
}
