/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Realtek RTL8192FU: 2.4 GHz, 802.11n, two antennas, USB. See n11.c.
 */
#include <linux/module.h>
#include <linux/usb.h>
#include "n11.h"
#include "../../rtw88/usb.h"
#include "rtw8192f_table.h"

/* its registers of the power, those that rtw88 has no name for */
#define R_FSM		0x0004		/* the state of the whole chip */
#define   FSM_MAC_ON	BIT(8)
#define   FSM_MAC_OFF	BIT(9)
#define   FSM_SW_LPS	BIT(10)
#define   FSM_SUSPEND	BIT(11)
#define   FSM_PCIE	BIT(12)
#define   FSM_PIN_OFF	BIT(15)
#define   FSM_WLON	BIT(16)
#define   FSM_POWER_OK	BIT(17)

static int
fsm_wait(struct rtw_dev *rtwdev, u32 mask, u32 want)
{
	u32 v;

	return (read_poll_timeout(rtw_read32, v, (v & mask) == want, 10, 20000, false, rtwdev, R_FSM));
}

static int
power_on(struct rtw_dev *rtwdev)
{
	int ret;

	rtw_write8(rtwdev, 0xfe4c, 0x80);			/* the bus waits longer for a register */
	/* from off to standing by */
	rtw_write16_clr(rtwdev, R_FSM, FSM_PIN_OFF | FSM_SUSPEND);
	rtw_write32_clr(rtwdev, REG_GPIO_INTM, BIT(16));
	rtw_write16_clr(rtwdev, R_FSM, FSM_PCIE | FSM_SUSPEND);
	/* and to life */
	rtw_write8_set(rtwdev, 0x0020, BIT(0));			/* 1.5 V for the analog part */
	rtw_write32_clr(rtwdev, REG_PAD_CTRL1, BIT(28));
	mdelay(1);
	rtw_write8_clr(rtwdev, 0x0000, BIT(5));
	rtw_write16_clr(rtwdev, R_FSM, FSM_PCIE | FSM_SUSPEND | FSM_SW_LPS);
	if ((ret = fsm_wait(rtwdev, FSM_POWER_OK, FSM_POWER_OK)))
		return (ret);
	rtw_write32_set(rtwdev, R_FSM, FSM_WLON);
	if ((ret = fsm_wait(rtwdev, FSM_MAC_ON | FSM_MAC_OFF, 0)))
		return (ret);
	rtw_write32_set(rtwdev, 0x0010, BIT(18));
	rtw_write16_clr(rtwdev, R_FSM, FSM_PIN_OFF);
	rtw_write16_clr(rtwdev, R_FSM, FSM_PCIE | FSM_SUSPEND);
	rtw_write32_set(rtwdev, 0x007c, BIT(31));
	rtw_write16_set(rtwdev, R_FSM, FSM_MAC_ON);
	if ((ret = fsm_wait(rtwdev, FSM_MAC_ON, 0)))
		return (ret);
	rtw_write8_set(rtwdev, 0x0010, BIT(6));
	/* the pin that can switch the radio off */
	rtw_write16_set(rtwdev, REG_GPIO_INTM, BIT(9));
	rtw_write16_clr(rtwdev, 0x0062, BIT(9) | BIT(1));
	rtw_write8_set(rtwdev, 0x0058, BIT(0));
	rtw_write8_clr(rtwdev, 0x0068, BIT(3));
	/* the radio out of reset, on both paths */
	rtw_write8_set(rtwdev, REG_RSV_CTRL, BIT(7));
	rtw_write16_set(rtwdev, 0x0068, BIT(14));
	rtw_write8(rtwdev, REG_RF_CTRL, 0);
	rtw_write8(rtwdev, 0x007b, 0);
	rtw_write8(rtwdev, REG_RF_CTRL, BIT_RF_EN | BIT_RF_RSTB | BIT_RF_SDM_RSTB);
	rtw_write8(rtwdev, 0x007b, BIT_RF_EN | BIT_RF_RSTB | BIT_RF_SDM_RSTB);
	rtw_write8_set(rtwdev, 0x0097, BIT(5));
	rtw_write8(rtwdev, 0x00dc, 0xcc);
	rtw_write8_clr(rtwdev, 0x0024, BIT(4) | BIT(3));
	rtw_write32(rtwdev, 0x1050, 0xffffffff);
	rtw_write8(rtwdev, 0x105b, 0xff);
	rtw_write8_clr(rtwdev, REG_RSV_CTRL, BIT(7));

	rtw_write16(rtwdev, REG_CR, 0);
	rtw_write16(rtwdev, REG_CR, 0x063f);			/* everything but sending and receiving */
	return (0);
}

static void
power_off(struct rtw_dev *rtwdev)
{
	u32 v;

	rtw_write8_clr(rtwdev, 0x04ec, BIT(1));
	rtw_write8(rtwdev, REG_CR, 0);
	rtw_write8(rtwdev, REG_TXPAUSE, 0xff);
	(void)read_poll_timeout(rtw_read32, v, v == 0, 10, 1000, false, rtwdev, 0x05f8);
	rtw_write8_clr(rtwdev, REG_SYS_FUNC_EN, BIT_FEN_BB_RSTB);
	udelay(2);
	rtw_write8_clr(rtwdev, REG_SYS_FUNC_EN, BIT_FEN_BB_GLB_RST);
	rtw_write16(rtwdev, REG_CR, 0x0003 | (rtw_read16(rtwdev, REG_CR) & 0xfd00));
	rtw_write8_set(rtwdev, 0x0553, BIT(5));
	/* its processor */
	rtw_write16_clr(rtwdev, REG_SYS_FUNC_EN, BIT_FEN_CPUEN << 8);
	rtw_write8(rtwdev, REG_MCUFW_CTRL, 0);
	/* standing by, then off */
	rtw_write16_clr(rtwdev, REG_GPIO_INTM, BIT(9));
	rtw_write32_set(rtwdev, R_FSM, FSM_WLON);
	rtw_write16_set(rtwdev, R_FSM, FSM_MAC_OFF);
	if (fsm_wait(rtwdev, FSM_MAC_OFF, 0))
		return;
	rtw_write8_set(rtwdev, 0x0000, BIT(5));
	rtw_write8_clr(rtwdev, 0x0020, BIT(0));
	rtw_write8(rtwdev, R_FSM + 3, 0x20);
	rtw_write32_mask(rtwdev, R_FSM, FSM_PCIE | FSM_SUSPEND, 1);
	rtw_write32_set(rtwdev, REG_GPIO_INTM, BIT(16));
}

static int
rtw8192f_mac_power(struct rtw_dev *rtwdev, bool on)
{
	if (on)
		return (power_on(rtwdev));
	power_off(rtwdev);
	return (0);
}

static void
rtw8192f_setup(struct rtw_dev *rtwdev)
{
	struct rtw_hal *hal = &rtwdev->hal;

	hal->rf_type = RF_2T2R;
	hal->rf_path_num = 2;
	hal->antenna_tx = hal->antenna_rx = BB_PATH_AB;
}

static int
rtw8192f_read_efuse(struct rtw_dev *rtwdev, u8 *map)
{
	struct rtw_efuse *efuse = &rtwdev->efuse;
	int ret = rtw8723x_read_efuse(rtwdev, map);

	rtwdev->own_board = map[0xca] == 0xff ? 1 : map[0xca] & 0x1f;	/* which amplifiers are around it */
	/* Bluetooth, where there is some, has an antenna for itself */
	efuse->rf_board_option &= 0x1f;
	efuse->bt_setting = 0;
	efuse->hw_cap.nss = efuse->hw_cap.ant_num = 2;
	efuse->hw_cap.bw = BIT(RTW_CHANNEL_WIDTH_20) | BIT(RTW_CHANNEL_WIDTH_40);
	return (ret);
}

/* A strong amplifier for sending stands behind the chip. */
static bool
has_amplifier(struct rtw_dev *rtwdev)
{
	u8 b = rtwdev->own_board;

	return (b == 7 || b == 8 || b == 9 || b == 12);
}

static void
rtw8192f_phy_set_param(struct rtw_dev *rtwdev)
{
	struct rtw_dm_info *dm_info = &rtwdev->dm_info;
	u8 cap = rtwdev->efuse.crystal_cap & 0x3f, path;
	int i;

	for (i = 0; i < ARRAY_SIZE(mac_8192f); i++)
		rtw_write8(rtwdev, mac_8192f[i].reg, mac_8192f[i].val);
	rtw_write16_set(rtwdev, REG_SYS_FUNC_EN, BIT_FEN_BB_GLB_RST | BIT_FEN_BB_RSTB);
	rtw_write8(rtwdev, REG_RF_CTRL, BIT_RF_EN | BIT_RF_RSTB | BIT_RF_SDM_RSTB);
	rtw_write8(rtwdev, 0x0022, 0x0f);
	rtw_write8(rtwdev, 0x0015, 0xe9);
	N11_FILL(rtwdev, bb_8192f);
	N11_FILL(rtwdev, agc_8192f);
	n11_fill_radio(rtwdev, RF_PATH_A, rf_a_8192f, ARRAY_SIZE(rf_a_8192f));
	n11_fill_radio(rtwdev, RF_PATH_B, rf_b_8192f, ARRAY_SIZE(rf_b_8192f));
	rtw_write16_set(rtwdev, 0x0078, BIT(4) | BIT(15));	/* the MAC's clock */
	rtw_write32(rtwdev, REG_FPGA0_XA_RF_SW_CTRL, 0x07700770);	/* switches and amplifiers as the baseband says */
	rtw_write32_mask(rtwdev, 0x0028, GENMASK(6, 1), cap);
	rtw_write32_mask(rtwdev, 0x0024, GENMASK(30, 25), cap);
	rtw_write32_set(rtwdev, REG_FPGA0_RFMOD, BIT_CCKEN | BIT_OFDMEN);
	rtw_write32_mask(rtwdev, REG_BB_RX_PATH_11N, 0xff, 0x33);	/* both antennas, both ways */

	n11_usb_settings(rtwdev, 0x5e, 0x1f1f, 0x50);
	for (path = 0; path < 2; path++)
		ewma_thermal_init(&dm_info->avg_thermal[path]);
	dm_info->pwr_trk_triggered = false;
	dm_info->thermal_meter_k = dm_info->thermal_meter_lck = rtwdev->efuse.thermal_meter_k;
	rtw8723x_lck(rtwdev);
}

/* What the factory found out about the gain of each path, for three parts of the band. */
static void
factory_gain(struct rtw_dev *rtwdev, u8 channel)
{
	static const u16 where[3] = { 0x1ec, 0x1ee, 0x1ea };
	u8 part = channel <= 3 ? 0 : channel <= 9 ? 1 : 2, all, g, path, half;

	if (rtw_read8_physical_efuse(rtwdev, where[1], &all) || all == 0xff)
		return;
	if (rtw_read8_physical_efuse(rtwdev, where[part], &g) || g == 0xff)
		g = all;
	for (path = 0; path < 2; path++) {
		rtw_write_rf(rtwdev, path, 0x55, BIT(5), 1);
		rtw_write_rf(rtwdev, path, 0xf5, BIT(18), 1);
		rtw_write_rf(rtwdev, path, 0xdf, BIT(7), 1);
		rtw_write_rf(rtwdev, path, 0xef, BIT(7), 1);
		for (half = 0; half < 2; half++) {
			rtw_write_rf(rtwdev, path, 0x33, 0x70000, part * 2 + half);
			rtw_write_rf(rtwdev, path, 0x33, 0x0003f, path ? g >> 4 : g & 0xf);
		}
		rtw_write_rf(rtwdev, path, 0xdf, BIT(7), 0);
		rtw_write_rf(rtwdev, path, 0xef, BIT(7), 0);
	}
}

static void
rtw8192f_set_channel(struct rtw_dev *rtwdev, u8 channel, u8 bw, u8 primary)
{
	/* the shape of what 1 to 11 Mbit/s send: 13 and 14 are close to the end of the band */
	u32 shape = channel == 13 ? 0xf8fe0001 : 0xe82c0001;
	bool wide = bw == RTW_CHANNEL_WIDTH_40, last = channel == 14;
	u32 rf = rtw_read_rf(rtwdev, RF_PATH_A, RF_CFGCH, RFREG_MASK);

	rtw_write32(rtwdev, 0x0a20, shape);
	rtw_write32(rtwdev, 0x0a24, last ? 0x0000b81c : 0x64b80c1c);
	rtw_write16(rtwdev, 0x0a28, last ? 0 : 0x8810);
	rtw_write32(rtwdev, 0x0aac, last ? 0x00003667 : 0x01235667);

	rf = (rf & ~(BIT(18) | BIT(17) | RFCFGCH_CHANNEL_MASK)) | channel;
	rtw_write_rf(rtwdev, RF_PATH_A, RF_CFGCH, RFREG_MASK, rf);
	rtw_write_rf(rtwdev, RF_PATH_B, RF_CFGCH, RFREG_MASK, rf);
	factory_gain(rtwdev, channel);

	rtw_set_channel_mac(rtwdev, channel, bw, primary);
	rtw_write32_clr(rtwdev, REG_OFDM0_TX_PSD_NOISE, GENMASK(31, 30));
	rtw_write32_mask(rtwdev, REG_FPGA0_RFMOD, BIT_MASK_RFMOD, wide);
	rtw_write32_mask(rtwdev, REG_FPGA1_RFMOD, BIT_MASK_RFMOD, wide);
	/* the clocks of its converters */
	rtw_write32_mask(rtwdev, REG_FPGA0_RFMOD, GENMASK(10, 8), 4);
	rtw_write32_mask(rtwdev, REG_FPGA0_RFMOD, GENMASK(13, 12), 2);
	rtw_write32_mask(rtwdev, 0x0ca4, GENMASK(27, 26), 2);
	if (wide)
		rtw_write32_mask(rtwdev, REG_CCK0_SYS, BIT_CCK_SIDE_BAND, primary == RTW_SC_20_UPPER);
	rtw_write32_set(rtwdev, REG_FPGA0_RFMOD, BIT_CCKEN);

	rf = (rf & ~RFCFGCH_BW_MASK) | (wide ? RFCFGCH_BW_40M : RFCFGCH_BW_20M);
	rtw_write_rf(rtwdev, RF_PATH_A, RF_CFGCH, RFREG_MASK, rf);
	rtw_write_rf(rtwdev, RF_PATH_B, RF_CFGCH, RFREG_MASK, rf);
	/* the filters for what comes in */
	rtw_write32_mask(rtwdev, 0x0e24, GENMASK(21, 20), 2);
	rtw_write32_mask(rtwdev, 0x0c10, GENMASK(29, 28), 2);
	rtw_write32_mask(rtwdev, 0x0948, 0x1ff, wide ? 0x003 : 0x1a3);
}

/* ---- the measurements ---- */

/* The three shots for a path: the tone sent, then two for what is received. */
static const struct shot { u16 pad[2]; u32 tx, rx, agc[2]; bool listen; } shots[3] = {
	{ { 0x0e9, 0x0e9 }, 0x8214000f, 0x28140000, { 0x00e62911, 0x00e62911 }, false },
	{ { 0x027, 0x067 }, 0x82160027, 0x28160000, { 0x0086a911, 0x0086a911 }, false },
	{ { 0x1e0, 0x1e0 }, 0x82170000, 0x28170000, { 0x0046a8d1, 0x0046a911 }, true },
};

static void
shoot(struct rtw_dev *rtwdev, u8 path, int k)
{
	const struct shot *s = &shots[k];
	u32 on = 0x18008c1c, off = 0x38008c1c, v;

	n11_iq_on(rtwdev, false);
	/* the converters, the switches and the antennas for it */
	rtw_write32(rtwdev, REG_ANALOG_P4, DIS_3WIRE);
	rtw_write32(rtwdev, 0x0d94, 0x44ffbb44);
	rtw_write32(rtwdev, 0x0e70, 0x00400040);
	rtw_write32(rtwdev, REG_BB_RX_PATH_11N, 0x6f005403);
	rtw_write32(rtwdev, REG_TRMUX_11N, 0x000804e4);
	rtw_write32(rtwdev, REG_BB_PWR_SAV1_11N, 0x04203400);
	rtw_write32(rtwdev, 0x0820, path ? 0x01000000 : 0x01000100);
	/* its radio */
	if (k == 0) {
		rtw_write_rf(rtwdev, path, 0xdf, BIT(4), 1);
	} else {
		rtw_write_rf(rtwdev, path, 0xdf, BIT(1), 1);
		rtw_write_rf(rtwdev, path, 0x35, RFREG_MASK, 0);
	}
	rtw_write_rf(rtwdev, path, 0xdf, BIT(11), 1);
	rtw_write_rf(rtwdev, path, 0x56, 0x3ff, k == 0 && has_amplifier(rtwdev) ? 0x30 : s->pad[path]);

	n11_iq_on(rtwdev, true);
	rtw_write32(rtwdev, REG_TXIQK_TONE_A_11N, path || s->listen ? off : on);
	rtw_write32(rtwdev, REG_RXIQK_TONE_A_11N, !path && s->listen ? on : off);
	rtw_write32(rtwdev, REG_TX_IQK_TONE_B, path && !s->listen ? on : off);
	rtw_write32(rtwdev, REG_RX_IQK_TONE_B, path && s->listen ? on : off);
	rtw_write32(rtwdev, path ? REG_TXIQK_PI_B : REG_TXIQK_PI_A_11N, s->tx);
	rtw_write32(rtwdev, path ? REG_RXIQK_PI_B : REG_RXIQK_PI_A_11N, s->rx);
	if (!s->listen)
		rtw_write32(rtwdev, REG_TXIQK_11N, 0x01007c00);
	rtw_write32(rtwdev, REG_RXIQK_11N, 0x01004800);
	rtw_write32(rtwdev, REG_IQK_AGC_RSP_11N, s->agc[path]);
	rtw_write32(rtwdev, REG_IQK_AGC_PTS_11N, 0xfa005800);
	rtw_write32(rtwdev, REG_IQK_AGC_PTS_11N, 0xf8005800);
	fsleep(15 * 1000);
	(void)read_poll_timeout(rtw_read32, v, v != 0, 5000, 25000, false, rtwdev, (s->listen ? 0x0ea8 : 0x0e98) + path * 0x20);
}

static void
measure(struct rtw_dev *rtwdev, u8 path, struct n11_iq *r)
{
	u32 leak;
	int try, i;

	for (try = 0; try < 2 && !r->tx_ok; try++) {
		shoot(rtwdev, path, 0);
		r->tx_ok = n11_iq_result(rtwdev, path, false, r->tx);
		n11_iq_on(rtwdev, false);
		/* what of the oscillator leaks into the signal, for each of the eight gains */
		rtw_write_rf(rtwdev, path, 0xef, BIT(4), 1);
		leak = rtw_read_rf(rtwdev, path, 0x58, RFREG_MASK);
		for (i = 0; i < 8; i++) {
			rtw_write_rf(rtwdev, path, 0x33, 0x1c000, i);
			rtw_write_rf(rtwdev, path, 0x33, 0x00fc0, u32_get_bits(leak, 0xfc000));
			rtw_write_rf(rtwdev, path, 0x33, 0x0003f, u32_get_bits(leak, 0x003f0));
		}
		rtw_write_rf(rtwdev, path, 0x00, BIT(14), 0);
		rtw_write_rf(rtwdev, path, 0xef, BIT(4), 0);
		rtw_write_rf(rtwdev, path, 0xdf, 0x00810, 0);
	}
	for (try = 0; try < 2 && !r->rx_ok; try++) {
		u16 tx[2];

		shoot(rtwdev, path, 1);
		if (n11_iq_result(rtwdev, path, false, tx)) {
			rtw_write32(rtwdev, REG_TXIQK_11N, BIT_SET_TXIQK_11N(tx[0], tx[1]));
			shoot(rtwdev, path, 2);
			r->rx_ok = n11_iq_result(rtwdev, path, true, r->rx);
			rtw_write_rf(rtwdev, path, 0x35, RFREG_MASK, 0x02000);
		}
		n11_iq_on(rtwdev, false);
		rtw_write_rf(rtwdev, path, 0xdf, BIT(11), 0);
		if (path)
			rtw_write_rf(rtwdev, path, 0xdf, BIT(1), 0);
	}
}

static void
rtw8192f_phy_calibration(struct rtw_dev *rtwdev)
{
	/* what it changes, and has to be as before */
	static const u16 words[] = { 0x0d94, 0x0e70, 0x0040, 0x0c04, 0x0c08, 0x0874, 0x0b68, 0x0b6c, 0x092c, 0x0930, 0x0938, 0x0a04 };
	static const u16 bytes[] = { REG_TXPAUSE, REG_BCN_CTRL, REG_BCN_CTRL + 1 };
	u32 w[ARRAY_SIZE(words)];
	u8 b[ARRAY_SIZE(bytes)], gain[2];
	int i;

	rtw8723x_lck(rtwdev);
	rtw_write32_clr(rtwdev, REG_FPGA0_RFMOD, BIT_OFDMEN);
	rtw_write32_set(rtwdev, REG_FPGA0_RFMOD, BIT_OFDMEN);

	n11_iq_on(rtwdev, false);
	for (i = 0; i < 2; i++)
		gain[i] = rtw_read8(rtwdev, n11_dig[i].addr);
	for (i = 0; i < ARRAY_SIZE(words); i++)
		w[i] = rtw_read32(rtwdev, words[i]);
	for (i = 0; i < ARRAY_SIZE(bytes); i++)
		b[i] = rtw_read8(rtwdev, bytes[i]);
	rtw_write32_set(rtwdev, 0x087c, BIT(31));
	rtw_write8(rtwdev, REG_TXPAUSE, 0xff);
	rtw_write8_clr(rtwdev, 0x0040, BIT(5));
	if (has_amplifier(rtwdev)) {
		/* it is kept out of it */
		rtw_write32_mask(rtwdev, 0x0930, 0xf, 7);
		rtw_write32_mask(rtwdev, 0x0930, 0xf00, 7);
		rtw_write32_mask(rtwdev, 0x0930, 0xf000, 7);
		rtw_write32_mask(rtwdev, 0x0938, 0xf0, 7);
		rtw_write32_mask(rtwdev, 0x0938, 0xf0000, 7);
		rtw_write32_mask(rtwdev, 0x093c, 0xf000, 7);
		rtw_write32_clr(rtwdev, 0x092c, 0x0812000d);
	}
	rtw_write_rf(rtwdev, RF_PATH_B, 0x00, RFREG_MASK, 0x10000);

	n11_calibrate(rtwdev, measure);

	n11_iq_on(rtwdev, false);
	rtw_write32(rtwdev, REG_ANALOG_P4, 0xcc0000c0);
	rtw_write32(rtwdev, 0x0820, 0x01000100);
	for (i = 0; i < ARRAY_SIZE(words); i++)
		rtw_write32(rtwdev, words[i], w[i]);
	for (i = 0; i < ARRAY_SIZE(bytes); i++)
		rtw_write8(rtwdev, bytes[i], b[i]);
	rtw_write32_clr(rtwdev, 0x087c, BIT(31));
	for (i = 0; i < 2; i++) {
		rtw_write8(rtwdev, n11_dig[i].addr, 0x50);
		rtw_write8(rtwdev, n11_dig[i].addr, gain[i]);
	}
}

/* Bits 26, 27 and 31 of the first word mean something else to it than to its sisters. */
static void
rtw8192f_checksum(struct rtw_dev *rtwdev, struct rtw_tx_pkt_info *pkt_info, u8 *txdesc)
{
	*(__le32 *)txdesc &= cpu_to_le32(~(BIT(31) | BIT(27) | BIT(26)));
	rtw8723x_fill_txdesc_checksum(rtwdev, pkt_info, txdesc);
}

static const struct rtw_chip_ops rtw8192f_ops = {
	N11_OPS,
	.phy_set_param = rtw8192f_phy_set_param,
	.read_efuse = rtw8192f_read_efuse,
	.set_channel = rtw8192f_set_channel,
	.cfg_ldo25 = rtw8723x_cfg_ldo25,
	.efuse_grant = rtw8723x_efuse_grant,
	.phy_calibration = rtw8192f_phy_calibration,
	.fill_txdesc_checksum = rtw8192f_checksum,
	.own_setup = rtw8192f_setup,
	.own_mac_power = rtw8192f_mac_power,
};

static const s8 lna_8192f[16] = { [0] = 14, [3] = -10, [5] = -28, [7] = -44 };

static const struct rtw_chip_info rtw8192f_hw_spec = {
	N11_SPEC,
	.ops = &rtw8192f_ops,
	.id = RTW_CHIP_TYPE_8192F,
	.fw_name = "rtlwifi/rtl8192fufw.bin",
	.rxff_size = 0x3fc0,
	.own_lna = lna_8192f,
};

#define CARD(v, p) { USB_DEVICE_AND_INTERFACE_INFO(v, p, 0xff, 0xff, 0xff), \
	.driver_info = (kernel_ulong_t)&rtw8192f_hw_spec }

static const struct usb_device_id rtw8192fu_ids[] = {
	CARD(0x0bda, 0xf192),
	CARD(0x0bda, 0x318b),
	CARD(0x0b05, 0x18f1),	/* ASUS USB-N13 C1 */
	CARD(0x7392, 0xb722),	/* Edimax EW-7722UTn V3 */
	CARD(0x2357, 0x0135),	/* TP-Link TL-WN8200ND */
	CARD(0x2001, 0x3328),	/* D-Link */
	{ },
};
MODULE_DEVICE_TABLE(usb, rtw8192fu_ids);

static struct usb_driver rtw8192fu_driver = {
	.name = "rtw8192fu",
	.id_table = rtw8192fu_ids,
	.probe = rtw_usb_probe,
	.disconnect = rtw_usb_disconnect,
};
module_usb_driver(rtw8192fu_driver);

MODULE_DESCRIPTION("Realtek RTL8192FU");
MODULE_LICENSE("Dual BSD/GPL");
