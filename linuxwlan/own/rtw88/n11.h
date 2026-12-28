/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * What our chips of 802.11n have in common: rtw8192e.c, rtw8192f.c and
 * rtw8710b.c. The functions are in rtw8192e.c and n11.c.
 */
#ifndef _OWN_RTW88_N11_H_
#define _OWN_RTW88_N11_H_

#include "../../rtw88/main.h"
#include "../../rtw88/coex.h"
#include "../../rtw88/debug.h"
#include "../../rtw88/efuse.h"
#include "../../rtw88/mac.h"
#include "../../rtw88/phy.h"
#include "../../rtw88/reg.h"
#include "../../rtw88/rx.h"
#include "../../rtw88/tx.h"
#include "../../rtw88/rtw8723x.h"

struct n11_reg { u32 reg, val; };

/* What a path adds to the two halves of its signal (I and Q), as the card measures it: X and Y, for sending and receiving. */
struct n11_iq { u16 tx[2], rx[2]; bool tx_ok, rx_ok; };

/* rtw8192e.c */
void n11_settings(struct rtw_dev *);
void n11_set_tx_power_index(struct rtw_dev *);
bool n11_iq_same(const u16 [2], const u16 [2]);
void n11_iq_correct_tx(struct rtw_dev *, u8 path, const u16 [2]);
void n11_iq_correct_rx(struct rtw_dev *, u8 path, const u16 [2]);
void n11_coex_init(struct rtw_dev *);
void n11_coex_gnt_fix(struct rtw_dev *);
void n11_coex_gnt_debug(struct rtw_dev *);
void n11_coex_rfe_type(struct rtw_dev *);
void n11_coex_tx_power(struct rtw_dev *, u8);
void n11_coex_rx_gain(struct rtw_dev *, bool);
extern const struct rtw_rfe_def n11_rfe_defs[1];
extern const struct rtw_intf_phy_para_table n11_no_phy_para;
extern const u8 n11_rssi_step[4];
extern const struct coex_rf_para n11_rf_para[1];

/* n11.c: the two that are only behind USB */
#define N11_FILL(rtwdev, t) do { \
	for (int i_ = 0; i_ < ARRAY_SIZE(t); i_++) { rtw_write32(rtwdev, (t)[i_].reg, (t)[i_].val); udelay(1); } } while (0)
void n11_fill_radio(struct rtw_dev *, u8 path, const struct n11_reg *, int n);
void n11_usb_settings(struct rtw_dev *, u8 ampdu_time, u16 aggregates, u8 us);
void n11_query_phy_status(struct rtw_dev *, u8 *, struct rtw_rx_pkt_stat *);
void n11_iq_on(struct rtw_dev *, bool);
bool n11_iq_result(struct rtw_dev *, u8 path, bool rx, u16 [2]);
void n11_calibrate(struct rtw_dev *, void (*measure)(struct rtw_dev *, u8, struct n11_iq *));
void n11_pwr_track(struct rtw_dev *);
void n11_no_ldo25(struct rtw_dev *, bool);
extern const struct rtw_page_table n11_usb_page_table[5];
extern const struct rtw_rqpn n11_usb_rqpn_table[5];
extern const struct rtw_hw_reg n11_dig[2];

#define N11_OPS \
	.power_on = rtw_power_on, \
	.power_off = rtw_power_off, \
	.mac_init = rtw8723x_mac_init, \
	.mac_postinit = rtw8723x_mac_postinit, \
	.query_phy_status = n11_query_phy_status, \
	.read_rf = rtw_phy_read_rf_sipi, \
	.write_rf = rtw_phy_write_rf_reg_sipi, \
	.false_alarm_statistics = rtw8723x_false_alarm_statistics, \
	.set_tx_power_index = n11_set_tx_power_index, \
	.pwr_track = n11_pwr_track, \
	.coex_set_init = n11_coex_init, \
	.coex_set_gnt_fix = n11_coex_gnt_fix, \
	.coex_set_gnt_debug = n11_coex_gnt_debug, \
	.coex_set_rfe_type = n11_coex_rfe_type, \
	.coex_set_wl_tx_power = n11_coex_tx_power, \
	.coex_set_wl_rx_gain = n11_coex_rx_gain

/* what rtw88 wants to know of a chip, where the two are the same */
#define N11_SPEC \
	.wlan_cpu = RTW_WCPU_8051, \
	.tx_pkt_desc_sz = 40, \
	.tx_buf_desc_sz = 16, \
	.rx_pkt_desc_sz = 24, \
	.rx_buf_desc_sz = 8, \
	.phy_efuse_size = 512, \
	.log_efuse_size = 512, \
	.ptct_efuse_size = 15, \
	.txff_size = 65536, \
	.rsvd_drv_pg_num = 8, \
	.page_size = 256, \
	.txgi_factor = 1, \
	.is_pwr_by_rate_dec = true, \
	.max_power_index = 0x3f, \
	.band = RTW_BAND_2G, \
	.dig_min = 0x20, \
	.usb_tx_agg_desc_num = 1, \
	.ht_supported = true, \
	.sys_func_en = 0xfd, \
	.page_table = n11_usb_page_table, \
	.rqpn_table = n11_usb_rqpn_table, \
	.prioq_addrs = &rtw8723x_common.prioq_addrs, \
	.intf_table = &n11_no_phy_para, \
	.dig = n11_dig, \
	.rf_sipi_addr = { 0x840, 0x844 }, \
	.rf_sipi_read_addr = rtw8723x_common.rf_sipi_addr, \
	.rfe_defs = n11_rfe_defs, \
	.rfe_defs_size = ARRAY_SIZE(n11_rfe_defs), \
	.c2h_ra_report_size = 4, \
	.old_datarate_fb_limit = true, \
	.iqk_threshold = 8, \
	.lck_threshold = 8, \
	.ampdu_density = IEEE80211_HT_MPDU_DENSITY_16, \
	.max_scan_ie_len = IEEE80211_MAX_DATA_LEN, \
	.pstdma_type = COEX_PSTDMA_FORCE_LPSOFF, \
	.bt_rssi_type = COEX_BTRSSI_RATIO, \
	.ant_isolation = 15, \
	.rssi_tolerance = 2, \
	.wl_rssi_step = n11_rssi_step, \
	.bt_rssi_step = n11_rssi_step, \
	.wl_rf_para_num = ARRAY_SIZE(n11_rf_para), \
	.wl_rf_para_tx = n11_rf_para, \
	.wl_rf_para_rx = n11_rf_para

#endif
