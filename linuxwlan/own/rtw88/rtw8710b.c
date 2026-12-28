/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Realtek RTL8710BU, sold as RTL8188GU: 2.4 GHz, 802.11n, one antenna, USB.
 * See n11.c. The chip is a small computer with Wi-Fi: its fuses and some of
 * its registers are on the other side of a window.
 */
#include <linux/module.h>
#include <linux/usb.h>
#include "n11.h"
#include "../../rtw88/usb.h"
#include "rtw8710b_table.h"

/* the window; rtw_usb_reg() in usb.c adds the 0x8000 to what is below 0x100 */
#define R_WIN_CTRL	0x006c
#define   WIN_READ	0x83000000
#define   WIN_WRITE	0x84000000
#define   WIN_FUSE	0x85000000
#define   WIN_BUSY	BIT(31)
#define R_WIN_DATA	0x009c
#define R_WIN_ADDR	0x00f8
/* behind it */
#define SYS_XTAL	0x40000060
#define SYS_USB		0x40000138
#define SYS_CFG0	0x400001f0

#define R_FUNC		0x0004
#define   FUNC_BB	(GENMASK(17, 16) | GENMASK(26, 24))
#define R_STATE		0x0020
#define   STATE_ON	BIT(0)
#define   STATE_OFF	BIT(1)

#define PACKAGE_S	0xfe		/* made by SMIC; the others are UMC's 0xee */

static int
window(struct rtw_dev *rtwdev, u32 addr, u32 cmd, u32 *data)
{
	u32 v;
	int ret;

	rtw_write32(rtwdev, R_WIN_ADDR, addr);
	if (cmd == WIN_WRITE)
		rtw_write32(rtwdev, R_WIN_DATA, *data);
	rtw_write32(rtwdev, R_WIN_CTRL, cmd);
	ret = read_poll_timeout(rtw_read32, v, !(v & WIN_BUSY), 10, 20000, false, rtwdev, R_WIN_CTRL);
	if (ret)
		rtw_warn(rtwdev, "0x%x behind the window does not answer\n", addr);
	else if (cmd != WIN_WRITE)
		*data = rtw_read32(rtwdev, R_WIN_DATA);
	return (ret);
}

static void
sys_mask(struct rtw_dev *rtwdev, u32 addr, u32 clear, u32 set)
{
	u32 v;

	if (window(rtwdev, addr, WIN_READ, &v))
		return;
	v = (v & ~clear) | set;
	(void)window(rtwdev, addr, WIN_WRITE, &v);
}

static int
rtw8710b_efuse_byte(struct rtw_dev *rtwdev, u16 addr, u8 *data)
{
	u32 v = 0xff;
	int ret = window(rtwdev, addr, WIN_FUSE, &v);

	*data = v;
	return (ret);
}

static void
rtw8710b_setup(struct rtw_dev *rtwdev)
{
	struct rtw_hal *hal = &rtwdev->hal;
	u32 cfg = 0;
	u8 package = 0xff;

	(void)window(rtwdev, SYS_CFG0, WIN_READ, &cfg);
	(void)rtw8710b_efuse_byte(rtwdev, 0xf8, &package);
	hal->chip_version = cfg;
	hal->cut_version = cfg & 0xf;
	hal->mp_chip = !(cfg & BIT(16));
	hal->rf_type = RF_1T1R;
	hal->rf_path_num = 1;
	hal->antenna_tx = hal->antenna_rx = BB_PATH_A;
	/* where the fuses do not say it, the maker does: 0 is SMIC */
	rtwdev->own_board = package == PACKAGE_S || (package == 0xff && u32_get_bits(cfg, 0xc0) == 0) ? PACKAGE_S : 0;
}

static int
rtw8710b_mac_power(struct rtw_dev *rtwdev, bool on)
{
	u32 v;
	int ret;

	if (!on) {
		rtw_write32(rtwdev, 0x8084, 0xffffffff);	/* its interrupts */
		rtw_write32(rtwdev, 0x8080, 0);
		sys_mask(rtwdev, SYS_USB, 0, BIT(5));
		rtw_write8(rtwdev, REG_CR, 0);
		rtw_write8(rtwdev, REG_TXPAUSE, 0xff);
		(void)read_poll_timeout(rtw_read32, v, v == 0, 10, 1000, false, rtwdev, 0x05f8);
		rtw_write8_clr(rtwdev, REG_SYS_FUNC_EN, BIT_FEN_BB_RSTB);
		udelay(2);
		rtw_write8_clr(rtwdev, REG_SYS_FUNC_EN, BIT_FEN_BB_GLB_RST);
		rtw_write16(rtwdev, REG_CR, 0x0003 | (rtw_read16(rtwdev, REG_CR) & 0xfd00));
		rtw_write8_set(rtwdev, 0x0553, BIT(5));
		rtw_write8_clr(rtwdev, REG_MCUFW_CTRL + 3, BIT(0));	/* its processor */
		rtw_write8(rtwdev, REG_MCUFW_CTRL, 0);
		rtw_write32_clr(rtwdev, R_FUNC, GENMASK(26, 24));
		rtw_write32_clr(rtwdev, R_FUNC, GENMASK(17, 16));
		rtw_write8_set(rtwdev, R_STATE, STATE_OFF);
		return (read_poll_timeout(rtw_read32, v, !(v & STATE_OFF), 10, 20000, false, rtwdev, R_STATE));
	}
	rtw_write8(rtwdev, 0xfe4c, 0x80);			/* the bus waits longer for a register */
	rtw_write8_clr(rtwdev, 0x0000, BIT(5));
	rtw_write8_set(rtwdev, R_FUNC, BIT(0));
	rtw_write8_set(rtwdev, R_STATE, STATE_ON);
	rtw_write8(rtwdev, 0x0050, 0);
	rtw_write8_set(rtwdev, 0x00f0, BIT(1));
	rtw_write8_clr(rtwdev, 0x005d, BIT(0));
	rtw_write8_set(rtwdev, R_FUNC, BIT(0));
	rtw_write8(rtwdev, 0x0056, 0x0e);
	rtw_write8_set(rtwdev, R_STATE, STATE_ON);
	ret = read_poll_timeout(rtw_read32, v, !(v & STATE_ON), 10, 20000, false, rtwdev, R_STATE);
	if (ret)
		return (ret);
	rtw_write16(rtwdev, REG_CR, 0);
	rtw_write16(rtwdev, REG_CR, 0x063f);			/* everything but sending and receiving */
	rtw_write8_set(rtwdev, REG_HWSEQ_CTRL, 0x7f);
	udelay(2);
	rtw_write8_clr(rtwdev, 0xfef9, BIT(0));
	sys_mask(rtwdev, SYS_USB, BIT(5), 0);
	rtw_write8_set(rtwdev, REG_MCUFW_CTRL + 1, BIT(0));	/* it wants this before a firmware comes */
	return (0);
}

/* Where things are in its fuses. */
static int
rtw8710b_read_efuse(struct rtw_dev *rtwdev, u8 *map)
{
	struct rtw_efuse *efuse = &rtwdev->efuse;

	if (map[0] != 0x95 || map[1] != 0x81)
		rtw_warn(rtwdev, "its fuses start with %02x%02x instead of 8195\n", map[1], map[0]);
	memcpy(&efuse->txpwr_idx_table[RF_PATH_A], map + 0x20, 12);
	if (map[0x20] == 0xff)					/* never measured: what Realtek takes then */
		memcpy(&efuse->txpwr_idx_table[RF_PATH_A], "\x2d\x2d\x2d\x2d\x2d\x2d\x2d\x2d\x2d\x2d\x2d\x02", 12);
	efuse->channel_plan = map[0xc8];
	efuse->crystal_cap = map[0xc9] == 0xff ? 0x20 : map[0xc9];
	efuse->thermal_meter[RF_PATH_A] = efuse->thermal_meter_k = map[0xca];
	ether_addr_copy(efuse->addr, map + 0x11a);
	efuse->rf_board_option = map[0x131] == 0xff ? 0 : map[0x131] & 0x1f;
	efuse->regd = efuse->rf_board_option & 7;
	efuse->country_code[0] = map[0x13b];
	efuse->rfe_option = 0;
	efuse->bt_setting = 0;
	efuse->hw_cap.nss = efuse->hw_cap.ant_num = 1;
	efuse->hw_cap.bw = BIT(RTW_CHANNEL_WIDTH_20) | BIT(RTW_CHANNEL_WIDTH_40);
	return (0);
}

static void
rtw8710b_phy_set_param(struct rtw_dev *rtwdev)
{
	struct rtw_dm_info *dm_info = &rtwdev->dm_info;
	bool s = rtwdev->own_board == PACKAGE_S;
	u32 cap = rtwdev->efuse.crystal_cap & 0x3f;
	int i;

	for (i = 0; i < ARRAY_SIZE(mac_8710b); i++)
		rtw_write8(rtwdev, mac_8710b[i].reg, mac_8710b[i].val);
	rtw_write32_set(rtwdev, R_FUNC, FUNC_BB);
	if (s)
		N11_FILL(rtwdev, bb_8710b_s);
	else
		N11_FILL(rtwdev, bb_8710b_u);
	N11_FILL(rtwdev, agc_8710b);
	if (s)
		n11_fill_radio(rtwdev, RF_PATH_A, rf_8710b_s, ARRAY_SIZE(rf_8710b_s));
	else
		n11_fill_radio(rtwdev, RF_PATH_A, rf_8710b_u, ARRAY_SIZE(rf_8710b_u));
	rtw_write32(rtwdev, REG_FPGA0_XA_RF_SW_CTRL, 0x07700770);	/* switches and amplifiers as the baseband says */
	sys_mask(rtwdev, SYS_XTAL, GENMASK(29, 18), cap << 24 | cap << 18);
	rtw_write32_set(rtwdev, REG_FPGA0_RFMOD, BIT_CCKEN | BIT_OFDMEN);
	rtw_write32_mask(rtwdev, REG_BB_RX_PATH_11N, 0xff, 0x11);

	n11_usb_settings(rtwdev, 0x5e, 0x0c14, 0x28);
	rtw_write32(rtwdev, 0x8080, 0);				/* no interrupts */
	rtw_write8_set(rtwdev, 0x076d, BIT(5) | BIT(4));	/* both its ports */
	rtw_write32_set(rtwdev, 0x005c, 0x107);

	ewma_thermal_init(&dm_info->avg_thermal[RF_PATH_A]);
	dm_info->pwr_trk_triggered = false;
	dm_info->thermal_meter_k = dm_info->thermal_meter_lck = rtwdev->efuse.thermal_meter_k;
	rtw8723x_lck(rtwdev);
}

static void
rtw8710b_set_channel(struct rtw_dev *rtwdev, u8 channel, u8 bw, u8 primary)
{
	bool wide = bw == RTW_CHANNEL_WIDTH_40, last = channel == 14;

	rtw_write_rf(rtwdev, RF_PATH_A, RF_CFGCH, RFCFGCH_CHANNEL_MASK, channel);
	/* the shape of what 1 to 11 Mbit/s send: 13 and 14 are close to the end of the band */
	rtw_write32(rtwdev, 0x0a24, last ? 0x0000b81c : 0x64b80c1c);
	rtw_write32(rtwdev, 0x0a28, last ? 0 : 0x00008810);
	rtw_write32(rtwdev, 0x0aac, last ? 0x00003667 : 0x01235667);
	rtw_write32(rtwdev, 0x0a20, channel == 13 ? 0xd1d80001 : 0xe82c0001);

	rtw_set_channel_mac(rtwdev, channel, bw, primary);
	rtw_write32_mask(rtwdev, REG_FPGA0_RFMOD, BIT_MASK_RFMOD, wide);
	rtw_write32_mask(rtwdev, REG_FPGA1_RFMOD, BIT_MASK_RFMOD, wide);
	if (wide)
		rtw_write32_mask(rtwdev, REG_CCK0_SYS, BIT_CCK_SIDE_BAND, primary == RTW_SC_20_UPPER);
	/* the clocks of its converters */
	rtw_write32_mask(rtwdev, REG_FPGA0_RFMOD, GENMASK(10, 8), 7);
	rtw_write32_mask(rtwdev, REG_FPGA0_RFMOD, GENMASK(14, 12), 5);
	rtw_write32_mask(rtwdev, REG_OFDM0_TX_PSD_NOISE, GENMASK(31, 28), 1);
	rtw_write32_mask(rtwdev, 0x0c10, GENMASK(29, 28), 1);
	rtw_write32_mask(rtwdev, 0x0864, GENMASK(30, 29), 1);
	/* the filter for what comes in */
	rtw_write32_mask(rtwdev, REG_BBRX_DFIR, BIT_RXBB_DFIR_EN, !wide);
	rtw_write32_mask(rtwdev, REG_BBRX_DFIR, GENMASK(23, 20), wide ? 0 : 8);
	rtw_write32_mask(rtwdev, REG_BBRX_DFIR, BIT_MASK_RXBB_DFIR, wide ? 0 : 0xa);
	rtw_write_rf(rtwdev, RF_PATH_A, RF_CFGCH, RFCFGCH_BW_MASK, wide ? 1 : 3);
}

/* ---- the measurements ---- */

/* The three shots: the tone sent, then two for what is received. */
static const struct shot { u32 rck, g2, mask, pad, tone_tx, tone_rx, tx, rx, agc, go; } shots[3] = {
	{ 0x20000, 0x07ff7, 0xfff, 0x1ed, 0x18008c1c, 0x38008c1c, 0x821403ff, 0x28160c06, 0x02002911, 0xfa000000 },
	{ 0x30000, 0xf1173, 0x3e0, 0x00f, 0x18008c1c, 0x38008c1c, 0x8216129f, 0x28160c00, 0x0046a911, 0xf9000000 },
	{ 0x30000, 0xf7ff2, 0xfff, 0x02a, 0x38008c1c, 0x18008c1c, 0x8216129f, 0x2816169f, 0x0046a911, 0xf9000000 },
};

static void
shoot(struct rtw_dev *rtwdev, int k)
{
	const struct shot *s = &shots[k];
	u32 way = rtw_read32(rtwdev, REG_BB_SEL_BTG);

	rtw_write32(rtwdev, REG_BB_SEL_BTG, 0x99000000);
	n11_iq_on(rtwdev, false);
	rtw_write_rf(rtwdev, RF_PATH_A, RF_LUTWE, 0x80000, 1);
	rtw_write_rf(rtwdev, RF_PATH_A, 0x30, RFREG_MASK, s->rck);
	rtw_write_rf(rtwdev, RF_PATH_A, 0x31, RFREG_MASK, 0x0000f);
	rtw_write_rf(rtwdev, RF_PATH_A, 0x32, RFREG_MASK, s->g2);
	rtw_write_rf(rtwdev, RF_PATH_A, 0xdf, BIT(11), 1);
	rtw_write_rf(rtwdev, RF_PATH_A, 0x56, s->mask, s->pad);

	n11_iq_on(rtwdev, true);
	rtw_write32(rtwdev, REG_TXIQK_TONE_A_11N, s->tone_tx);
	rtw_write32(rtwdev, REG_RXIQK_TONE_A_11N, s->tone_rx);
	rtw_write32(rtwdev, REG_TXIQK_PI_A_11N, s->tx);
	rtw_write32(rtwdev, REG_RXIQK_PI_A_11N, s->rx);
	if (k < 2)
		rtw_write32(rtwdev, REG_TXIQK_11N, 0x01007c00);
	rtw_write32(rtwdev, REG_RXIQK_11N, 0x01004800);
	rtw_write32(rtwdev, REG_IQK_AGC_RSP_11N, s->agc);
	rtw_write32(rtwdev, REG_IQK_AGC_PTS_11N, s->go);
	rtw_write32(rtwdev, REG_IQK_AGC_PTS_11N, 0xf8000000);
	fsleep(10 * 1000);
	rtw_write32(rtwdev, REG_BB_SEL_BTG, way);
}

static void
measure(struct rtw_dev *rtwdev, u8 path, struct n11_iq *r)
{
	u32 leak = 0;
	u16 tx[2];
	int try;

	for (try = 0; try < 2 && !r->tx_ok; try++) {
		shoot(rtwdev, 0);
		r->tx_ok = n11_iq_result(rtwdev, path, false, r->tx);
		n11_iq_on(rtwdev, false);
		rtw_write_rf(rtwdev, RF_PATH_A, 0xdf, BIT(11), 0);
		leak = rtw_read_rf(rtwdev, RF_PATH_A, 0x08, RFREG_MASK);
	}
	for (try = 0; try < 2 && !r->rx_ok; try++) {
		bool ok;

		shoot(rtwdev, 1);
		ok = n11_iq_result(rtwdev, path, false, tx);
		if (ok) {
			rtw_write32(rtwdev, REG_TXIQK_11N, BIT_SET_TXIQK_11N(tx[0], tx[1]));
			shoot(rtwdev, 2);
			r->rx_ok = n11_iq_result(rtwdev, path, true, r->rx) &&
			    r->rx[0] > IQK_RX_X_LOWER && r->rx[0] < IQK_RX_X_UPPER && abs(iqkxy_to_s32(r->rx[1])) < IQK_RX_Y_LMT;
		}
		n11_iq_on(rtwdev, false);
		rtw_write_rf(rtwdev, RF_PATH_A, 0xdf, BIT(11), 0);
		if (ok)
			rtw_write_rf(rtwdev, RF_PATH_A, 0x08, RFREG_MASK, leak);
	}
}

static void
rtw8710b_phy_calibration(struct rtw_dev *rtwdev)
{
	struct rtw8723x_iqk_backup_regs saved = {};
	u32 radio;
	int i;

	rtw8723x_lck(rtwdev);
	rtw8723x_iqk_backup_regs(rtwdev, &saved);
	radio = rtw_read_rf(rtwdev, RF_PATH_A, 0xb0, RFREG_MASK);
	for (i = 0; i < RTW8723X_IQK_ADDA_REG_NUM; i++)
		rtw_write32(rtwdev, rtw8723x_common.iqk_adda_regs[i], 0x03c00016);
	if (!(rtw_read32(rtwdev, 0x0820) & BIT(8))) {
		rtw_write32(rtwdev, 0x0820, 0x01000100);
		rtw_write32(rtwdev, 0x0828, 0x01000100);
	}
	rtw_write8(rtwdev, REG_TXPAUSE, 0xff);
	rtw_write32_set(rtwdev, REG_CCK_ANT_SEL_11N, 0x0f000000);
	rtw_write32(rtwdev, 0x0e70, 0x03c00010);
	rtw_write32(rtwdev, REG_BB_RX_PATH_11N, 0x03a05601);
	rtw_write32(rtwdev, REG_TRMUX_11N, 0x000800e4);
	rtw_write32(rtwdev, REG_BB_PWR_SAV1_11N, 0x25204000);

	n11_calibrate(rtwdev, measure);

	n11_iq_on(rtwdev, false);
	rtw8723x_iqk_restore_regs(rtwdev, &saved);
	rtw_write32(rtwdev, REG_BB_SEL_BTG, saved.bb_sel_btg);
	rtw_write_rf(rtwdev, RF_PATH_A, 0xb0, RFREG_MASK, radio);
}

static const struct rtw_chip_ops rtw8710b_ops = {
	N11_OPS,
	.phy_set_param = rtw8710b_phy_set_param,
	.read_efuse = rtw8710b_read_efuse,
	.set_channel = rtw8710b_set_channel,
	.cfg_ldo25 = n11_no_ldo25,
	.efuse_grant = n11_no_ldo25,
	.phy_calibration = rtw8710b_phy_calibration,
	.fill_txdesc_checksum = rtw8723x_fill_txdesc_checksum,
	.own_setup = rtw8710b_setup,
	.own_mac_power = rtw8710b_mac_power,
	.own_efuse_byte = rtw8710b_efuse_byte,
};

static const s8 lna_8710b[16] = { [2] = 0, [3] = -12, [5] = -36, [6] = -42, [7] = -52 };

/* Two makers, two firmwares. */
#define SPEC(fw) { \
	N11_SPEC, \
	.ops = &rtw8710b_ops, \
	.id = RTW_CHIP_TYPE_8710B, \
	.fw_name = fw, \
	.rxff_size = 0x4000, \
	.own_lna = lna_8710b, \
}
static const struct rtw_chip_info rtw8710b_smic = SPEC("rtlwifi/rtl8710bufw_SMIC.bin");
static const struct rtw_chip_info rtw8710b_umc = SPEC("rtlwifi/rtl8710bufw_UMC.bin");

/* Who made it is behind the window, and asked before rtw88 knows the card. */
static int
rtw8710bu_probe(struct usb_interface *intf, const struct usb_device_id *id)
{
	struct usb_device *udev = interface_to_usbdev(intf);
	struct usb_device_id mine = *id;
	__le32 *buf = kmalloc(sizeof(*buf), GFP_KERNEL);
	bool smic = false;
	int i, ret;

	if (buf == NULL)
		return (-ENOMEM);
	*buf = cpu_to_le32(SYS_CFG0);
	ret = usb_control_msg(udev, usb_sndctrlpipe(udev, 0), RTW_USB_CMD_REQ, RTW_USB_CMD_WRITE, 0x8000 | R_WIN_ADDR, 0, buf, 4, 500);
	*buf = cpu_to_le32(WIN_READ);
	if (ret == 4)
		ret = usb_control_msg(udev, usb_sndctrlpipe(udev, 0), RTW_USB_CMD_REQ, RTW_USB_CMD_WRITE, 0x8000 | R_WIN_CTRL, 0, buf, 4, 500);
	for (i = 0; ret == 4 && i < 255; i++) {
		ret = usb_control_msg(udev, usb_rcvctrlpipe(udev, 0), RTW_USB_CMD_REQ, RTW_USB_CMD_READ, 0x8000 | R_WIN_CTRL, 0, buf, 4, 500);
		if (ret == 4 && !(le32_to_cpu(*buf) & WIN_BUSY)) {
			ret = usb_control_msg(udev, usb_rcvctrlpipe(udev, 0), RTW_USB_CMD_REQ, RTW_USB_CMD_READ, 0x8000 | R_WIN_DATA, 0, buf, 4, 500);
			smic = ret == 4 && u32_get_bits(le32_to_cpu(*buf), 0xc0) == 0;
			break;
		}
	}
	kfree(buf);
	if (ret < 0)
		return (ret);
	mine.driver_info = (kernel_ulong_t)(smic ? &rtw8710b_smic : &rtw8710b_umc);
	return (rtw_usb_probe(intf, &mine));
}

static const struct usb_device_id rtw8710bu_ids[] = {
	{ USB_DEVICE_AND_INTERFACE_INFO(0x0bda, 0xb711, 0xff, 0xff, 0xff) },	/* RTL8188GU */
	{ USB_DEVICE_AND_INTERFACE_INFO(0x0bda, 0x2005, 0xff, 0xff, 0xff) },
	{ },
};
MODULE_DEVICE_TABLE(usb, rtw8710bu_ids);

static struct usb_driver rtw8710bu_driver = {
	.name = "rtw8710bu",
	.id_table = rtw8710bu_ids,
	.probe = rtw8710bu_probe,
	.disconnect = rtw_usb_disconnect,
};
module_usb_driver(rtw8710bu_driver);

MODULE_DESCRIPTION("Realtek RTL8188GU (RTL8710BU)");
MODULE_LICENSE("Dual BSD/GPL");
