/* MediaTek's MT7610, MT7630 and MT7650: the card's memory, on and off, what the stack asks. ISC licence, see mt76x0.h. */
#include "mt76x0.h"
#include "mcu.h"
#include "x0_tables.h"

#define X0_MEMORY	512	/* what the card's memory has, in bytes */

/* ---- on and off ---- */

void
mt76x0_chip_onoff(struct mt76x02_dev *dev, bool on, bool reset)
{
	const u32 resets = MT_WLAN_FUN_CTRL_WLAN_RESET | MT_WLAN_FUN_CTRL_WLAN_RESET_RF;
	const u32 ready = MT_CMB_CTRL_XTAL_RDY | MT_CMB_CTRL_PLL_LD;
	u32 v = mt76_rr(dev, MT_WLAN_FUN_CTRL);

	if (reset) {
		v = (v | MT_WLAN_FUN_CTRL_GPIO_OUT_EN) & ~MT_WLAN_FUN_CTRL_FRC_WL_ANT_SEL;
		if (v & MT_WLAN_FUN_CTRL_WLAN_EN) {
			mt76_wr(dev, MT_WLAN_FUN_CTRL, v | resets);
			udelay(20);
			v &= ~resets;
		}
	}
	mt76_wr(dev, MT_WLAN_FUN_CTRL, v);
	udelay(20);

	/* the clock stays: without it the card does not even say what it is */
	if (on)
		v |= MT_WLAN_FUN_CTRL_WLAN_EN | MT_WLAN_FUN_CTRL_WLAN_CLK_EN;
	else
		v &= ~MT_WLAN_FUN_CTRL_WLAN_EN;
	mt76_wr(dev, MT_WLAN_FUN_CTRL, v);
	udelay(20);
	if (on && !mt76_poll(dev, MT_CMB_CTRL, ready, ready, 2000))
		dev_err(dev->mt76.dev, "the card's crystal and clock do not become ready\n");
}

/* frames that still are in the card: 0x438, 0xa30 and 0xa34 count its pages */
static bool
x0_sent_all(struct mt76x02_dev *dev)
{
	return (mt76_rr(dev, 0x0438) == 0 && (mt76_rr(dev, 0x0a30) & 0xff) == 0 &&
	    (mt76_rr(dev, 0x0a34) & 0x00ff00ff) == 0);
}

void
mt76x0_mac_stop(struct mt76x02_dev *dev)
{
	int i, empty;

	mt76_clear(dev, MT_TXOP_CTRL_CFG, MT_TXOP_ED_CCA_EN);
	for (i = 0; i < 200 && !x0_sent_all(dev); i++)
		drm_msleep(10);
	if (!mt76_poll(dev, MT_MAC_STATUS, MT_MAC_STATUS_TX, 0, 1000))
		dev_warn(dev->mt76.dev, "the card does not stop sending\n");
	mt76_clear(dev, MT_MAC_SYS_CTRL, MT_MAC_SYS_CTRL_ENABLE_TX | MT_MAC_SYS_CTRL_ENABLE_RX);
	/* empty for a few looks one after another */
	for (i = empty = 0; i < 200 && empty < 6; i++) {
		if ((mt76_rr(dev, MT_RXQ_STA) & 0x00ff0000) == 0 && mt76_rr(dev, 0x0a30) == 0 && mt76_rr(dev, 0x0a34) == 0)
			empty++;
		else
			drm_msleep(1);
	}
	if (!mt76_poll(dev, MT_MAC_STATUS, MT_MAC_STATUS_RX, 0, 1000))
		dev_warn(dev->mt76.dev, "the card does not stop receiving\n");
}

/* ---- what the card's memory says ---- */

static bool
x0_memory_good(struct mt76x02_dev *dev)
{
	const u8 *m = dev->mt76.eeprom.data;
	u16 id = get_unaligned_le16(m);

	if (id == 0)
		id = get_unaligned_le16(m + MT_EE_PCI_ID);
	return (id == 0x7610 || id == 0x7650);
}

/* the fuses are written in pieces; without a few free bytes in the list of the pieces nothing sensible is in them */
static bool
x0_fuses_good(struct mt76x02_dev *dev)
{
	u8 map[round_up(MT_EFUSE_USAGE_MAP_SIZE, 16)];
	int i, first = -1, last = -1;

	if (mt76x02_get_efuse_data(dev, MT_EE_USAGE_MAP_START, map, sizeof(map), MT_EE_PHYSICAL_READ))
		return (false);
	for (i = 0; i < MT_EFUSE_USAGE_MAP_SIZE; i++)
		if (map[i] == 0) {
			if (first < 0)
				first = i;
			last = i;
		}
	return (first < 0 || MT_EFUSE_USAGE_MAP_SIZE - (last - first + 1) >= 5);
}

static int
x0_memory(struct mt76x02_dev *dev)
{
	int error, given;
	u16 v;
	u8 low;

	given = mt76_eeprom_init(&dev->mt76, X0_MEMORY);
	if (given < 0)
		return (given);
	if (!given || !x0_memory_good(dev)) {
		if (!x0_fuses_good(dev)) {
			dev_err(dev->mt76.dev, "nothing was written into the card's memory\n");
			return (-EINVAL);
		}
		error = mt76x02_get_efuse_data(dev, 0, dev->mt76.eeprom.data, X0_MEMORY, MT_EE_READ);
		if (error)
			return (error);
	}
	v = mt76x02_eeprom_get(dev, MT_EE_VERSION);
	dev_info(dev->mt76.dev, "the card's memory is of version %d.%d\n", v >> 8, v & 0xff);

	memcpy(dev->mphy.macaddr, (u8 *)dev->mt76.eeprom.data + MT_EE_MAC_ADDR, ETH_ALEN);
	error = mt76_eeprom_override(&dev->mphy);
	if (error)
		return (error);
	mt76x02_mac_setaddr(dev, dev->mphy.macaddr);

	mt76x02_eeprom_parse_hw_cap(dev);
	if (dev->no_2ghz)
		dev->mphy.cap.has_2ghz = false;
	if (x0_chip(dev) == 0x7630) {
		/* it has one band, whatever its memory says */
		dev->mphy.cap.has_2ghz = true;
		dev->mphy.cap.has_5ghz = false;
	}

	/* the crystal: where it is, less what is made up for the heat */
	low = mt76x02_eeprom_get(dev, MT_EE_FREQ_OFFSET);
	dev->cal.rx.freq_offset = mt76x02_field_valid(low) ? low : 0;
	low = mt76x02_eeprom_get(dev, MT_EE_TSSI_BOUND4) >> 8;
	if (mt76x02_field_valid(low))
		dev->cal.rx.freq_offset -= mt76x02_sign_extend(low, 8);
	/* the thermometer */
	low = mt76x02_eeprom_get(dev, MT_EE_2G_TARGET_POWER) >> 8;
	dev->cal.rx.temp_offset = mt76x02_field_valid(low) ? mt76x02_sign_extend(low, 8) : -10;
	return (0);
}

/* ---- the start ---- */

int
mt76x0_init_hardware(struct mt76x02_dev *dev)
{
	const u32 resets = MT_MAC_SYS_CTRL_RESET_CSR | MT_MAC_SYS_CTRL_RESET_BBP;
	int error, i;

	if (!mt76x02_wait_for_wpdma(&dev->mt76, 1000))
		return (-EIO);
	if (!mt76x02_wait_for_mac(&dev->mt76))
		return (-ETIMEDOUT);

	mt76_wr(dev, MT_MAC_SYS_CTRL, resets);
	drm_msleep(200);
	mt76_clear(dev, MT_MAC_SYS_CTRL, resets);
	error = mt76x02_mcu_function_select(dev, Q_SELECT, 1);
	if (error)
		return (error);

	mt76_wr_rp(dev, MT_MCU_MEMMAP_WLAN, x0_mac_common, ARRAY_SIZE(x0_mac_common));
	mt76_wr_rp(dev, MT_MCU_MEMMAP_WLAN, x0_mac, ARRAY_SIZE(x0_mac));
	mt76_clear(dev, MT_MAC_SYS_CTRL, resets);
	mt76_set(dev, MT_EXT_CCA_CFG, MT_EXT_CCA_CFG_CCA_MASK);
	mt76_clear(dev, MT_FCE_L2_STUFF, MT_FCE_L2_STUFF_WR_MPDU_LEN_EN);
	/* which queue is for management (9) and which for the firmware (8) */
	mt76_rmw(dev, MT_WMM_CTRL, 0x3ff, 0x201);
	if (!mt76x02_wait_for_txrx_idle(&dev->mt76))
		return (-EIO);
	error = x0_bbp_init(dev);
	if (error)
		return (error);
	dev->mt76.rxfilter = mt76_rr(dev, MT_RX_FILTR_CFG);

	/* nobody's keys, no stations */
	for (i = 0; i < 16 * 4; i++)
		mt76x02_mac_shared_key_setup(dev, i / 4, i % 4, NULL);
	for (i = 0; i < 256; i++)
		mt76x02_mac_wcid_setup(dev, i, 0, NULL);

	error = x0_memory(dev);
	if (error)
		return (error);
	x0_radio_init(dev);
	return (0);
}

/* how loud each channel may be: what the card can and what the country allows */
static void
x0_loudness(struct mt76x02_dev *dev, struct ieee80211_supported_band *band)
{
	struct mt76x02_rate_power t;
	int i;

	for (i = 0; i < band->n_channels; i++) {
		struct ieee80211_channel *c = &band->channels[i];

		x0_rate_power(dev, c, &t);
		c->orig_mpwr = (mt76x02_get_max_rate_power(&t) + x0_channel_power(dev, c)) / 2;
		c->max_power = min_t(int, c->max_reg_power, c->orig_mpwr);
	}
}

int
mt76x0_register_device(struct mt76x02_dev *dev)
{
	int error;

	error = mt76x02_init_device(dev);
	if (error)
		return (error);
	mt76x02_config_mac_addr_list(dev);
	error = mt76_register_device(&dev->mt76, true, mt76x02_rates, 12);
	if (error)
		return (error);
	if (dev->mphy.cap.has_2ghz)
		x0_loudness(dev, &dev->mphy.sband_2g.sband);
	if (dev->mphy.cap.has_5ghz) {
		dev->mphy.sband_5g.sband.vht_cap.cap &= ~IEEE80211_VHT_CAP_RXLDPC;
		x0_loudness(dev, &dev->mphy.sband_5g.sband);
	}
	return (0);
}

/* ---- what the stack asks ---- */

int
mt76x0_set_channel(struct mt76_phy *phy)
{
	struct mt76x02_dev *dev = container_of(phy->dev, struct mt76x02_dev, mt76);
	bool pci = mt76_is_mmio(&dev->mt76);

	mt76x02_pre_tbtt_enable(dev, false);
	if (pci)
		tasklet_disable(&dev->dfs_pd.dfs_tasklet);
	/* the work of the channel before is not for this one */
	cancel_delayed_work_sync(&dev->cal_work);
	x0_radio_channel(dev, &phy->chandef);
	mt76x02_mac_cc_reset(dev);
	mt76x02_edcca_init(dev);
	if (pci) {
		mt76x02_dfs_init_params(dev);
		tasklet_enable(&dev->dfs_pd.dfs_tasklet);
	}
	mt76x02_pre_tbtt_enable(dev, true);
	return (0);
}

static void
x0_allowed_power(struct mt76x02_dev *dev, int half_db)
{
	dev->txpower_conf = mt76_get_sar_power(&dev->mphy, dev->mphy.chandef.chan, half_db);
	if (test_bit(MT76_STATE_RUNNING, &dev->mphy.state))
		x0_radio_power(dev);
}

int
mt76x0_config(struct ieee80211_hw *hw, int radio, u32 changed)
{
	struct mt76x02_dev *dev = hw->priv;

	if (changed & IEEE80211_CONF_CHANGE_CHANNEL)
		mt76_update_channel(&dev->mphy);
	mutex_lock(&dev->mt76.mutex);
	if (changed & IEEE80211_CONF_CHANGE_POWER)
		x0_allowed_power(dev, hw->conf.power_level * 2);
	if (changed & IEEE80211_CONF_CHANGE_MONITOR) {
		/* the bit means: throw away what is not for us */
		if (hw->conf.flags & IEEE80211_CONF_MONITOR)
			dev->mt76.rxfilter &= ~MT_RX_FILTR_CFG_PROMISC;
		else
			dev->mt76.rxfilter |= MT_RX_FILTR_CFG_PROMISC;
		mt76_wr(dev, MT_RX_FILTR_CFG, dev->mt76.rxfilter);
	}
	mutex_unlock(&dev->mt76.mutex);
	return (0);
}

int
mt76x0_set_sar_specs(struct ieee80211_hw *hw, const struct cfg80211_sar_specs *sar)
{
	struct mt76x02_dev *dev = hw->priv;
	int error = -EINVAL;

	mutex_lock(&dev->mt76.mutex);
	if (cfg80211_chandef_valid(&dev->mphy.chandef))
		error = mt76_init_sar_power(hw, sar);
	if (error == 0)
		x0_allowed_power(dev, hw->conf.power_level * 2);
	mutex_unlock(&dev->mt76.mutex);
	return (error);
}
