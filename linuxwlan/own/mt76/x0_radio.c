/* The radio of MediaTek's MT7610, MT7630 and MT7650. ISC licence, see mt76x0.h. */
#include "mt76x0.h"
#include "mcu.h"
#include "x0_tables.h"

#define WHEN_2G		0x0100
#define WHEN_5G		0x0200
#define WHEN_20		1
#define WHEN_40		2
#define WHEN_10		4
#define WHEN_80		8

/*
 * The radio's own registers: 8 banks of 128 bytes. On PCI Express they are
 * behind one register of the card, on USB the firmware writes them.
 */
static int
x0_rf_door(struct mt76x02_dev *dev, u32 what)
{
	if (!mt76_poll(dev, MT_RF_CSR_CFG, MT_RF_CSR_CFG_KICK, 0, 100))
		return (-ETIMEDOUT);
	mt76_wr(dev, MT_RF_CSR_CFG, what | MT_RF_CSR_CFG_KICK);
	return (0);
}

static u32
x0_rf_where(u32 reg)
{
	return (FIELD_PREP(MT_RF_CSR_CFG_REG_BANK, reg >> 16) |
	    FIELD_PREP(MT_RF_CSR_CFG_REG_ID, reg & 0x7f));
}

static int
x0_rf_put(struct mt76x02_dev *dev, u32 reg, u8 value)
{
	int error;

	if (test_bit(MT76_REMOVED, &dev->mphy.state))
		return (-ENODEV);
	if (x0_on_usb(dev)) {
		struct mt76_reg_pair one = { reg, value };

		return (mt76_wr_rp(dev, X0_MCU_RADIO, &one, 1));
	}
	mutex_lock(&dev->phy_mutex);
	error = x0_rf_door(dev, x0_rf_where(reg) | MT_RF_CSR_CFG_WR | value);
	mutex_unlock(&dev->phy_mutex);
	if (error)
		dev_err(dev->mt76.dev, "the radio does not take register %u of bank %u\n", reg & 0x7f, reg >> 16);
	return (error);
}

/* the value, or a negative error */
static int
x0_rf_get(struct mt76x02_dev *dev, u32 reg)
{
	int ret;
	u32 v;

	if (test_bit(MT76_REMOVED, &dev->mphy.state))
		return (-ENODEV);
	if (x0_on_usb(dev)) {
		struct mt76_reg_pair one = { reg, 0 };

		ret = mt76_rd_rp(dev, X0_MCU_RADIO, &one, 1);
		return (ret < 0 ? ret : (int)(one.value & 0xff));
	}
	mutex_lock(&dev->phy_mutex);
	ret = x0_rf_door(dev, x0_rf_where(reg));
	if (ret == 0 && !mt76_poll(dev, MT_RF_CSR_CFG, MT_RF_CSR_CFG_KICK, 0, 100))
		ret = -ETIMEDOUT;
	if (ret == 0) {
		v = mt76_rr(dev, MT_RF_CSR_CFG);
		/* the answer names the register it is of */
		ret = (v & (MT_RF_CSR_CFG_REG_BANK | MT_RF_CSR_CFG_REG_ID)) == x0_rf_where(reg) ?
		    (int)FIELD_GET(MT_RF_CSR_CFG_DATA, v) : -EIO;
	}
	mutex_unlock(&dev->phy_mutex);
	if (ret < 0)
		dev_err(dev->mt76.dev, "the radio does not tell register %u of bank %u\n", reg & 0x7f, reg >> 16);
	return (ret);
}

static void
x0_rf_bits(struct mt76x02_dev *dev, u32 reg, u8 out, u8 in)
{
	int v = x0_rf_get(dev, reg);

	if (v >= 0)
		x0_rf_put(dev, reg, (v & ~out) | in);
}

static void
x0_rf_list(struct mt76x02_dev *dev, const struct mt76_reg_pair *l, int n)
{
	if (x0_on_usb(dev)) {
		mt76_wr_rp(dev, X0_MCU_RADIO, l, n);
		return;
	}
	for (; n > 0; n--, l++)
		if (x0_rf_put(dev, l->reg, l->value))
			return;
}

/* what belongs to a width and a band, of a list that has all of them */
static void
x0_rf_mode(struct mt76x02_dev *dev, const struct x0_rf_when *l, int n, u16 width, u16 band)
{
	for (; n > 0; n--, l++)
		if ((l->when & 0xff) == width && ((l->when & 0xff00) == 0 || (l->when & band)))
			x0_rf_put(dev, l->reg, l->value);
}

/* ---- the baseband ---- */

static void
x0_bbp_mode_set(struct mt76x02_dev *dev, u16 mode, int lna)
{
	int i;

	for (i = 0; i < ARRAY_SIZE(x0_bbp_mode); i++) {
		const struct x0_bbp_when *b = &x0_bbp_mode[i];
		u32 v = b->value;

		if ((b->when & mode) != mode)
			continue;
		/* an amplifier before the chip: so much less in it, in half dB */
		if (b->reg == MT_BBP(AGC, 8) && lna)
			v = (v & ~MT_BBP_AGC_GAIN) |
			    FIELD_PREP(MT_BBP_AGC_GAIN, (u8)(FIELD_GET(MT_BBP_AGC_GAIN, v) - 2 * lna));
		mt76_wr(dev, b->reg, v);
	}
}

int
x0_bbp_init(struct mt76x02_dev *dev)
{
	u32 v = 0;
	int i;

	for (i = 0; i < 20 && (v == 0 || v == ~0u); i++)
		v = mt76_rr(dev, MT_BBP(CORE, 0));
	if (v == 0 || v == ~0u) {
		dev_err(dev->mt76.dev, "the baseband does not answer\n");
		return (-EIO);
	}
	mt76_wr_rp(dev, MT_MCU_MEMMAP_WLAN, x0_bbp, ARRAY_SIZE(x0_bbp));
	x0_bbp_mode_set(dev, WHEN_2G | WHEN_20, 0);
	mt76_wr_rp(dev, MT_MCU_MEMMAP_WLAN, x0_dcoc, ARRAY_SIZE(x0_dcoc));
	return (0);
}

/* ---- the sending power ---- */

/* six bits with a sign */
static s8
x0_s6(u16 v)
{
	return ((s8)(v << 2) >> 2);
}

/* what is said for the rates, two to a byte and four to a word of the card's memory */
void
x0_rate_power(struct mt76x02_dev *dev, struct ieee80211_channel *chan, struct mt76x02_rate_power *t)
{
	bool low = chan->band == NL80211_BAND_2GHZ;
	const u16 base = MT_EE_TX_POWER_BYRATE_BASE;
	/* where, and the first of its four rates */
	const struct { u16 at; s8 *rate; } w[] = {
		{ base, t->cck },
		{ low ? base + 2 : 0x120, t->ofdm }, { low ? base + 4 : 0x122, t->ofdm + 4 },
		{ low ? base + 6 : 0x124, t->ht }, { low ? base + 8 : 0x126, t->ht + 4 },
	};
	u16 v;
	int i;

	memset(t, 0, sizeof(*t));
	for (i = 0; i < ARRAY_SIZE(w); i++) {
		v = mt76x02_eeprom_get(dev, w[i].at);
		w[i].rate[0] = w[i].rate[1] = x0_s6(v);
		w[i].rate[2] = w[i].rate[3] = x0_s6(v >> 8);
	}
	v = mt76x02_eeprom_get(dev, 0x12c);
	t->vht[0] = x0_s6(v);
	t->vht[1] = x0_s6(v >> 8);
}

/* more or less for a wide channel */
static s8
x0_width_power(struct mt76x02_dev *dev)
{
	struct cfg80211_chan_def *def = &dev->mphy.chandef;
	bool high = def->chan->band == NL80211_BAND_5GHZ;
	u16 v;

	if (def->width == NL80211_CHAN_WIDTH_80)
		v = mt76x02_eeprom_get(dev, MT_EE_5G_TARGET_POWER) >> 8;
	else if (def->width == NL80211_CHAN_WIDTH_40)
		v = mt76x02_eeprom_get(dev, MT_EE_TX_POWER_DELTA_BW40) >> (high ? 8 : 0);
	else
		return (0);
	return (mt76x02_rate_power_val(v & 0xff));
}

/*
 * The power of a channel, in half dBm.  The card's memory has a byte for each
 * of these channels, two to a word; one that is not there has that of the
 * next lower one of its word.
 */
static int
x0_power_at(int chan)
{
	/* the last channel of each word of 5 GHz; it is in the upper half */
	static const u8 words[] = { 38, 44, 48, 54, 60, 64, 102, 108, 112, 118, 124, 128, 134, 140, 151, 157, 161, 167, 171, 175 };
	int i;

	if (chan <= 14)
		return (MT_EE_TX_POWER_DELTA_BW80 + chan - 1);
	/* the middle of 80 MHz: the lower half of the word above it */
	switch (chan) {
	case 42: return (MT_EE_TX_POWER_0_GRP4_TSSI_SLOPE + 2 + 2);
	case 58: return (MT_EE_TX_POWER_0_GRP4_TSSI_SLOPE + 2 + 8);
	case 106: return (MT_EE_TX_POWER_0_GRP4_TSSI_SLOPE + 2 + 14);
	case 122: return (MT_EE_TX_POWER_0_GRP4_TSSI_SLOPE + 2 + 20);
	case 155: return (MT_EE_TX_POWER_0_GRP4_TSSI_SLOPE + 2 + 30);
	}
	for (i = 0; i < ARRAY_SIZE(words); i++)
		if (chan <= words[i])
			return (MT_EE_TX_POWER_0_GRP4_TSSI_SLOPE + 2 + 2 * i + (chan == words[i]));
	return (MT_EE_TX_POWER_0_GRP4_TSSI_SLOPE + 2);
}

s8
x0_channel_power(struct mt76x02_dev *dev, struct ieee80211_channel *chan)
{
	int at, v;

	if (x0_measures(dev)) {
		v = mt76x02_eeprom_get(dev, chan->band == NL80211_BAND_5GHZ ?
		    MT_EE_5G_TARGET_POWER : MT_EE_2G_TARGET_POWER) & 0xff;
		return (v - dev->rate_power.ofdm[7] + x0_width_power(dev));
	}
	at = x0_power_at(chan->hw_value);
	v = mt76x02_eeprom_get(dev, at & ~1) >> (at & 1 ? 8 : 0) & 0xff;
	return (v > 0x3f ? 5 : v);
}

void
x0_radio_power(struct mt76x02_dev *dev)
{
	struct mt76x02_rate_power *t = &dev->rate_power;
	struct ieee80211_channel *chan = dev->mphy.chandef.chan;
	s8 base;

	x0_rate_power(dev, chan, t);
	if (!x0_measures(dev))
		mt76x02_add_rate_power_offset(t, x0_width_power(dev));
	base = x0_channel_power(dev, chan);
	/* what is allowed is said for the whole, what the card is told is the difference to the channel's */
	mt76x02_add_rate_power_offset(t, base);
	mt76x02_limit_rate_power(t, dev->txpower_conf);
	dev->mphy.txpower_cur = mt76x02_get_max_rate_power(t);
	mt76x02_add_rate_power_offset(t, -base);
	dev->target_power = base;
	mt76x02_phy_set_txpower(dev, base, base);
}

/* ---- what the card measures ---- */

/* let the baseband measure; false: it did not */
static bool
x0_measure(struct mt76x02_dev *dev, u32 what)
{
	mt76_wr(dev, MT_BBP(CORE, 34), what);
	if (mt76_poll_msec(dev, MT_BBP(CORE, 34), BIT(4), 0, 200))
		return (true);
	mt76_clear(dev, MT_BBP(CORE, 34), BIT(4));
	return (false);
}

static void
x0_bbp_reset(struct mt76x02_dev *dev)
{
	mt76_set(dev, MT_BBP(CORE, 4), BIT(0));
	usleep_range(500, 1000);
	mt76_clear(dev, MT_BBP(CORE, 4), BIT(0));
}

/* what the detector shows when nothing is sent */
static void
x0_measure_nothing(struct mt76x02_dev *dev)
{
	bool high = dev->mphy.chandef.chan->band == NL80211_BAND_5GHZ;

	if (high)
		x0_rf_bits(dev, RF(0, 67), 0x0f, 0);
	/* the converters are switched by hand */
	mt76_wr(dev, MT_RF_SETTING_0, 0x60002237);
	mt76_wr(dev, MT_RF_BYPASS_0, ~0);
	x0_bbp_reset(dev);
	/* the sender runs on zeros meanwhile */
	mt76_wr(dev, MT_BBP(CORE, 34), high ? 0x80055 : 0x80050);
	mt76_wr(dev, MT_BBP(TXBE, 6), BIT(31));
	mt76_poll_msec(dev, MT_BBP(CORE, 34), BIT(4), 0, 200);
	dev->cal.tssi_dc = mt76_rr(dev, MT_BBP(CORE, 35)) & 0xff;
	mt76_wr(dev, MT_RF_BYPASS_0, 0);
	mt76_wr(dev, MT_BBP(TXBE, 6), 0);
	x0_bbp_reset(dev);
	if (high)
		x0_rf_bits(dev, RF(0, 67), 0x0f, 0x04);
}

/* 20 log10(v), in 1/32 dB; v from 1 */
static int
x0_db(u32 v)
{
	int n = fls(v) - 1, i;
	u32 m = v << (15 - n), frac = 0;	/* 1.0 to 2.0, with 15 bits behind the point */

	/* the logarithm to the base 2, bit by bit: square; beyond 2 the bit is one */
	for (i = 0; i < 10; i++) {
		m = (m * m) >> 15;
		frac <<= 1;
		if (m >= BIT(16)) {
			m >>= 1;
			frac |= 1;
		}
	}
	/* 6.0206 dB, 192.66 of 1/32 dB, for each doubling */
	return ((int)(((n << 10) + frac) * 19266u / 100u) >> 10);
}

/*
 * The power that a frame was sent with, against the one that was wanted: the
 * difference goes into the correction that the card adds to all of them.
 */
static void
x0_power_check(struct mt76x02_dev *dev)
{
	struct ieee80211_channel *chan = dev->mphy.chandef.chan;
	bool high = chan->band == NL80211_BAND_5GHZ;
	/* rates of 802.11a/g as they are in the frame's head: 6, 9, ... 54 */
	static const u8 legacy[8] = { 0xb, 0xf, 0xa, 0xe, 0x9, 0xd, 0x8, 0xc };
	int sent, want, slope, off, i, rate, amp, step, err, now;
	u8 head[3], bound[7];
	u32 v;
	u16 ee;

	if (!x0_measure(dev, high ? 0x80055 : 0x80050))
		return;
	sent = (int)(s8)(mt76_rr(dev, MT_BBP(CORE, 35)) & 0xff);
	sent = high ? (sent & 0xff) + 128 : sent & 0xff;
	/* what kind of frame that was */
	for (i = 0; i < 3; i++) {
		mt76_wr(dev, MT_BBP(CORE, 34), 0x80041 + i);
		head[i] = mt76_rr(dev, MT_BBP(CORE, 35)) & 0xff;
	}
	want = mt76_rr(dev, MT_TX_ALC_CFG_0) & MT_TX_ALC_CFG_0_CH_INIT_0;
	switch (head[0] & 7) {
	case 0:
		rate = head[0] >> 5 & 3;
		want += dev->rate_power.cck[rate];
		amp = mt76_rr(dev, MT_RF_PA_MODE_CFG0) >> (2 * rate) & 3;
		break;
	case 1:
		for (rate = 0; rate < 8 && legacy[rate] != head[0] >> 4; rate++)
			;
		if (rate == 8)
			return;
		want += dev->rate_power.ofdm[rate];
		amp = mt76_rr(dev, MT_RF_PA_MODE_CFG0) >> (2 * (rate + 4)) & 3;
		break;
	default:
		rate = (head[0] & 7) == 4 ? head[1] & 0xf : head[1] & 0x7f;
		if (rate > 9)
			return;
		want += rate > 7 ? dev->rate_power.vht[rate - 8] : dev->rate_power.ht[rate];
		amp = mt76_rr(dev, MT_RF_PA_MODE_CFG1) >> (2 * rate) & 3;
		break;
	}

	/* the detector's line, from the card's memory: steepness and height */
	if (high) {
		if (mt76x02_eeprom_copy(dev, MT_EE_TSSI_BOUND1, bound, sizeof(bound)) < 0)
			return;
		for (i = 0; i < sizeof(bound) && bound[i] && chan->hw_value > bound[i]; i++)
			;
		ee = mt76x02_eeprom_get(dev, MT_EE_TSSI_SLOPE_5G + 2 * i);
		off = ee >> 8;
		if (off >= 64)		/* s6 and s7 are both met */
			off -= 256;
		off = (off - 50) << 10;
	} else {
		ee = mt76x02_eeprom_get(dev, MT_EE_TSSI_SLOPE_2G);
		off = (s8)(ee >> 8) << 9;
	}
	slope = ee & 0xff;

	/* from here on in 1/8192 dB; `want` was in half dB */
	want <<= 12;
	if (amp == 1)
		want += high ? 0 : 29491;	/* 3.6 dB for the way the amplifier works */
	else if (amp)
		want += 4424;			/* 0.54 */
	if ((head[0] & 7) == 0) {
		v = mt76_rr(dev, MT_BBP(CORE, 1)) & BIT(5);	/* channel 14's filter */
		if (x0_chip(dev) == 0x7630 && !x0_on_usb(dev))
			want += v ? 18841 : 12288;	/* 2.3, 1.5 */
		else if (v)
			want += 6554;			/* 0.8 */
	}
	switch (mt76_rr(dev, MT_BBP(TXBE, 4)) & 3) {	/* the digital scale */
	case 1: want -= 6 * 8192; break;
	case 2: want -= 12 * 8192; break;
	case 3: want += 6 * 8192; break;
	}

	now = sent - dev->cal.tssi_dc;
	if (now < 1)
		return;		/* below what it shows of nothing: that says nothing */
	err = want - (x0_db(now) * slope + off);
	/* at its end it cannot say how much more it is */
	if (err > 0 && sent > (high ? 254 : 126))
		err = 0;
	/* to and fro around the same place within half a dB: it stays */
	if ((err ^ dev->cal.tssi_target) < 0 && abs(err) < 4096 && abs(dev->cal.tssi_target) < 4096 &&
	    abs(err) <= abs(dev->cal.tssi_target))
		err = 0;
	else
		dev->cal.tssi_target = err;

	step = (err + (err > 0 ? 2048 : -2048)) / 4096;
	v = mt76_get_field(dev, MT_TX_ALC_CFG_1, MT_TX_ALC_CFG_1_TEMP_COMP);
	step = clamp_t(int, x0_s6(v) + step, -32, 31);
	mt76_rmw_field(dev, MT_TX_ALC_CFG_1, MT_TX_ALC_CFG_1_TEMP_COMP, step & 0x3f);
}

/* cards that do not measure what they send: by the temperature */
static void
x0_heat_check(struct mt76x02_dev *dev)
{
	static const struct { u32 reg; u8 value; } probe[3] = { { RF(7, 73), 0x02 }, { RF(0, 66), 0x23 }, { RF(0, 67), 0x01 } };
	int was[3], i, heat;

	for (i = 0; i < 3; i++)
		if ((was[i] = x0_rf_get(dev, probe[i].reg)) < 0)
			return;
	for (i = 0; i < 3; i++)
		x0_rf_put(dev, probe[i].reg, probe[i].value);
	if (x0_measure(dev, 0x80055)) {
		/* 3.5 degrees each, from 25 */
		heat = (s8)(mt76_rr(dev, MT_BBP(CORE, 35)) & 0xff);
		heat = clamp_t(int, (heat - dev->cal.rx.temp_offset) * 35 / 10 + 25, -128, 127);
		if (abs(heat - dev->cal.temp_vco) > 20) {
			mt76x02_mcu_calibrate(dev, X0_CAL_VCO, dev->mphy.chandef.chan->hw_value);
			dev->cal.temp_vco = heat;
		}
		if (abs(heat - dev->cal.temp) > 30) {
			mt76x0_phy_calibrate(dev, false);
			dev->cal.temp = heat;
		}
	}
	for (i = 0; i < 3; i++)
		x0_rf_put(dev, probe[i].reg, was[i]);
}

/* ---- how much the receiver amplifies ---- */

static void
x0_gain_put(struct mt76x02_dev *dev)
{
	mt76_rmw_field(dev, MT_BBP(AGC, 8), MT_BBP_AGC_GAIN,
	    (u8)(dev->cal.agc_gain_cur[0] - dev->cal.agc_gain_adjust));
	if ((dev->mphy.chandef.chan->flags & IEEE80211_CHAN_RADAR) && x0_chip(dev) != 0x7630)
		mt76x02_phy_dfs_adjust_agc(dev);
}

static void
x0_gain_follow(struct mt76x02_dev *dev)
{
	int rssi = mt76_get_min_avg_rssi(&dev->mt76, 0), near;
	bool step;

	dev->cal.avg_rssi_all = rssi = rssi ? rssi : -75;
	/* 0 far, 1, 2 next to the access point */
	near = (rssi > mt76x02_get_rssi_gain_thresh(dev)) + (rssi > mt76x02_get_low_rssi_gain_thresh(dev));
	step = dev->cal.low_gain < 0 || (dev->cal.low_gain == 2) != (near == 2);
	dev->cal.low_gain = near;
	if (!step) {
		if (mt76x02_phy_adjust_vga_gain(dev))
			x0_gain_put(dev);
		return;
	}
	dev->cal.agc_gain_adjust = near == 2 ? 0 : 10;
	dev->cal.agc_gain_cur[0] = dev->cal.agc_gain_init[0] - (near == 2 ? 10 : 0);
	x0_gain_put(dev);
	mt76_rr(dev, MT_RX_STAT_1);	/* what it counted wrongly until now: forgotten by reading */
}

static void
x0_follow(struct work_struct *w)
{
	struct mt76x02_dev *dev = container_of(w, struct mt76x02_dev, cal_work.work);

	x0_gain_follow(dev);
	if (x0_measures(dev))
		x0_power_check(dev);
	else
		x0_heat_check(dev);
	ieee80211_queue_delayed_work(dev->mt76.hw, &dev->cal_work, 4 * MT_CALIBRATE_INTERVAL);
}

/* ---- a channel ---- */

/* the amplifiers before and behind the chip, as its memory says for this channel */
static void
x0_receive_gain(struct mt76x02_dev *dev, struct ieee80211_channel *chan)
{
	s8 lna2, lna5[3], v;
	u16 off;
	int i;

	mt76x02_get_rx_gain(dev, chan->band, &off, &lna2, lna5);
	dev->cal.rx.lna_gain = mt76x02_get_lna_gain(dev, &lna2, lna5, chan);
	for (i = 0; i < ARRAY_SIZE(dev->cal.rx.rssi_offset); i++) {
		v = off >> (8 * i);
		dev->cal.rx.rssi_offset[i] = v >= -10 && v <= 10 ? v : 0;
	}
}

/* chan: the middle of the whole width */
static void
x0_tune(struct mt76x02_dev *dev, int chan, u16 band, u16 width)
{
	const struct x0_synth *s = NULL;
	int i;

	for (i = 0; i < ARRAY_SIZE(x0_synth); i++)
		if (x0_synth[i].chan == chan)
			s = &x0_synth[i];
	if (s != NULL) {
		band = s->band;
		/* from the end, as the maker does; the part that counts fractions starts anew */
		for (i = 11; i >= 0; i--) {
			if (i == 4 && s->sdm)
				x0_rf_put(dev, RF(0, 30), s->r26[4] & 0x7f);
			x0_rf_put(dev, RF(0, 26 + i), s->r26[i]);
		}
		x0_rf_bits(dev, RF(0, 24), 0x03, s->xo);
	} else
		dev_warn(dev->mt76.dev, "channel %d is not in the table\n", chan);

	x0_rf_mode(dev, x0_rf_width, ARRAY_SIZE(x0_rf_width), width, band);
	for (i = 0; i < ARRAY_SIZE(x0_rf_band); i++)
		if (x0_rf_band[i].when & band)
			x0_rf_put(dev, x0_rf_band[i].reg, x0_rf_band[i].value);

	/* an amplifier outside the chip: bit 2 for 5 GHz, 3 for 2.4 */
	mt76_clear(dev, MT_RF_MISC, BIT(2) | BIT(3));
	if (mt76x02_ext_pa_enabled(dev, band & WHEN_2G ? NL80211_BAND_2GHZ : NL80211_BAND_5GHZ)) {
		mt76_set(dev, MT_RF_MISC, band & WHEN_2G ? BIT(3) : BIT(2));
		for (i = 0; i < ARRAY_SIZE(x0_rf_ext_pa); i++)
			if (x0_rf_ext_pa[i].when & band)
				x0_rf_put(dev, x0_rf_ext_pa[i].reg, x0_rf_ext_pa[i].value);
	}
	mt76_wr(dev, MT_TX0_RF_GAIN_ATTEN, band & WHEN_2G ? 0x63707400 : 0x686a7800);
	mt76_clear(dev, MT_TX_ALC_CFG_1, band & WHEN_2G ? ~0x896400ffu : ~0x890400ffu);
}

void
x0_radio_channel(struct mt76x02_dev *dev, struct cfg80211_chan_def *def)
{
	struct ieee80211_channel *chan = def->chan;
	bool low = chan->band == NL80211_BAND_2GHZ;
	/* which 20 MHz of the width is the first one, from below; and whose sensing is asked in which order */
	static const u8 order[4][4] = { { 0, 1, 2, 3 }, { 1, 0, 2, 3 }, { 2, 3, 1, 0 }, { 3, 2, 1, 0 } };
	u16 band = low ? WHEN_2G : WHEN_5G, width = WHEN_20;
	int part = 0, middle = chan->hw_value;

	switch (def->width) {
	case NL80211_CHAN_WIDTH_40:
		part = def->center_freq1 < chan->center_freq;
		middle += part ? -2 : 2;
		width = WHEN_40;
		break;
	case NL80211_CHAN_WIDTH_80:
		part = clamp_t(int, ((int)chan->center_freq - (int)def->center_freq1 + 30) / 20, 0, 3);
		middle += 6 - 4 * part;
		width = WHEN_80;
		break;
	default:
		break;
	}

	if (x0_on_usb(dev))
		mt76x02_mcu_function_select(dev, BW_SETTING, width == WHEN_80 ? 2 : width == WHEN_40 ? 1 : 0);
	else
		mt76_wr(dev, MT_TX_SW_CFG0, width == WHEN_20 ? 0x601 : 0x201);
	mt76x02_phy_set_bw(dev, def->width, part);
	mt76x02_phy_set_band(dev, chan->band, part & 1);
	mt76_rmw(dev, MT_EXT_CCA_CFG,
	    MT_EXT_CCA_CFG_CCA0 | MT_EXT_CCA_CFG_CCA1 | MT_EXT_CCA_CFG_CCA2 | MT_EXT_CCA_CFG_CCA3 | MT_EXT_CCA_CFG_CCA_MASK,
	    FIELD_PREP(MT_EXT_CCA_CFG_CCA0, order[part][0]) | FIELD_PREP(MT_EXT_CCA_CFG_CCA1, order[part][1]) |
	    FIELD_PREP(MT_EXT_CCA_CFG_CCA2, order[part][2]) | FIELD_PREP(MT_EXT_CCA_CFG_CCA3, order[part][3]) |
	    FIELD_PREP(MT_EXT_CCA_CFG_CCA_MASK, BIT(part)));

	if (low)
		x0_rf_list(dev, x0_rf_2g, ARRAY_SIZE(x0_rf_2g));
	else
		x0_rf_list(dev, x0_rf_5g, ARRAY_SIZE(x0_rf_5g));
	/* banks 5 and 6 are the two bands' senders: one of them is on */
	x0_rf_put(dev, RF(5, 0), low ? 0x45 : 0x44);
	x0_rf_put(dev, RF(6, 0), low ? 0x44 : 0x45);
	mt76_wr(dev, MT_TX_ALC_VGA3, low ? 0x00050007 : 0x00000005);
	mt76_wr(dev, MT_TX0_RF_GAIN_CORR, low ? 0x003e0002 : 0x01010102);
	x0_tune(dev, middle, band, width);

	/* Japan's filter */
	if (middle == 14)
		mt76_set(dev, MT_BBP(CORE, 1), BIT(5));
	else
		mt76_clear(dev, MT_BBP(CORE, 1), BIT(5));
	x0_receive_gain(dev, chan);
	x0_bbp_mode_set(dev, band | width, dev->cal.rx.lna_gain);
	x0_rf_bits(dev, RF(0, 4), 0, BIT(7));	/* the oscillator finds its place */
	if (test_bit(MT76_SCANNING, &dev->mphy.state))
		return;

	mt76x02_init_agc_gain(dev);
	mt76x0_phy_calibrate(dev, false);
	x0_radio_power(dev);
	ieee80211_queue_delayed_work(dev->mt76.hw, &dev->cal_work, MT_CALIBRATE_INTERVAL);
}

/* the firmware does the work */
void
mt76x0_phy_calibrate(struct mt76x02_dev *dev, bool first)
{
	struct ieee80211_channel *chan = dev->mphy.chandef.chan;
	bool high = chan->band == NL80211_BAND_5GHZ;
	u32 power, ibi, part;

	if (x0_chip(dev) == 0x7630)
		return;		/* does it by itself */
	if (first) {
		mt76x02_mcu_calibrate(dev, X0_CAL_R, 0);
		mt76x02_mcu_calibrate(dev, X0_CAL_VCO, chan->hw_value);
		usleep_range(10, 20);
		if (x0_measures(dev)) {
			mt76_wr(dev, MT_MAC_SYS_CTRL, MT_MAC_SYS_CTRL_ENABLE_RX);
			x0_measure_nothing(dev);
			mt76_wr(dev, MT_MAC_SYS_CTRL, MT_MAC_SYS_CTRL_ENABLE_TX | MT_MAC_SYS_CTRL_ENABLE_RX);
		}
	}
	power = mt76_rr(dev, MT_TX_ALC_CFG_0);
	mt76_wr(dev, MT_TX_ALC_CFG_0, 0);
	usleep_range(500, 700);
	ibi = mt76_rr(dev, MT_BBP(IBI, 9));
	mt76_wr(dev, MT_BBP(IBI, 9), 0xffffff7e);
	/* the part of the band */
	part = !high ? 0x600 : chan->hw_value < 100 ? 0x701 : chan->hw_value < 140 ? 0x801 : 0x901;
	mt76x02_mcu_calibrate(dev, X0_CAL_ALL, part);
	mt76x02_mcu_calibrate(dev, X0_CAL_LC, high);
	usleep_range(15000, 20000);
	mt76_wr(dev, MT_BBP(IBI, 9), ibi);
	mt76_wr(dev, MT_TX_ALC_CFG_0, power);
	mt76x02_mcu_calibrate(dev, X0_CAL_RX_DC, 1);
}

/* ---- the start ---- */

/* one antenna or two, shared with Bluetooth or not */
static void
x0_antennas(struct mt76x02_dev *dev)
{
	u16 ant = mt76x02_eeprom_get(dev, MT_EE_ANTENNA), conf2 = mt76x02_eeprom_get(dev, MT_EE_NIC_CONF_2);
	u32 wlan = mt76_rr(dev, MT_WLAN_FUN_CTRL) & ~(BIT(5) | BIT(6));
	u32 coex = mt76_rr(dev, MT_COEXCFG3) & ~GENMASK(5, 2);

	ant &= ~(BIT(12) | BIT(14));
	if (ant & MT_EE_ANTENNA_DUAL) {
		coex |= BIT(3);
		if ((conf2 & (MT_EE_NIC_CONF_2_ANT_OPT | MT_EE_NIC_CONF_2_ANT_DIV)) == MT_EE_NIC_CONF_2_ANT_DIV)
			ant |= BIT(12);		/* the better of the two */
		else
			coex |= BIT(4);
		if (dev->mphy.cap.has_2ghz)
			wlan |= BIT(6);
	} else if (dev->mphy.cap.has_5ghz)
		coex |= BIT(3) | BIT(4);
	else {
		coex |= BIT(1);
		wlan |= BIT(6);
	}
	if (x0_chip(dev) == 0x7630)
		ant |= BIT(11) | BIT(14);
	mt76_wr(dev, MT_WLAN_FUN_CTRL, wlan);
	mt76_rmw(dev, MT_CMB_CTRL, 0xffff, ant);
	mt76_rmw(dev, MT_CSR_EE_CFG1, 0xffff, mt76x02_eeprom_get(dev, MT_EE_CFG1_INIT));
	mt76_clear(dev, MT_COEXCFG0, BIT(2));
	mt76_wr(dev, MT_COEXCFG3, coex);
}

/* three registers are not the same in all of these chips */
static u8
x0_rf_own(struct mt76x02_dev *dev, u32 reg, u8 value)
{
	bool combo = x0_chip(dev) == 0x7630, plain = !x0_on_usb(dev) && x0_chip(dev) == 0x7610;

	switch (reg) {
	case RF(0, 3): return (x0_on_usb(dev) ? 0x73 : combo ? 0x70 : 0x63);
	case RF(0, 21): return (plain ? 0x10 : 0x12);
	case RF(5, 2): return (combo ? 0x1d : plain ? 0x00 : 0x0c);
	}
	return (value);
}

void
x0_radio_init(struct mt76x02_dev *dev)
{
	int i;

	INIT_DELAYED_WORK(&dev->cal_work, x0_follow);
	x0_antennas(dev);

	for (i = 0; i < ARRAY_SIZE(x0_rf_central); i++)
		x0_rf_put(dev, x0_rf_central[i].reg, x0_rf_own(dev, x0_rf_central[i].reg, x0_rf_central[i].value));
	for (i = 0; i < ARRAY_SIZE(x0_rf_2g); i++)
		x0_rf_put(dev, x0_rf_2g[i].reg, x0_rf_own(dev, x0_rf_2g[i].reg, x0_rf_2g[i].value));
	x0_rf_list(dev, x0_rf_5g, ARRAY_SIZE(x0_rf_5g));
	x0_rf_list(dev, x0_rf_vga, ARRAY_SIZE(x0_rf_vga));
	x0_rf_mode(dev, x0_rf_width, ARRAY_SIZE(x0_rf_width), WHEN_20, WHEN_2G);
	for (i = 0; i < ARRAY_SIZE(x0_rf_band); i++)
		if (x0_rf_band[i].when & WHEN_2G)
			x0_rf_put(dev, x0_rf_band[i].reg, x0_rf_band[i].value);

	/* how far the crystal is off */
	x0_rf_put(dev, RF(0, 22), min_t(u8, dev->cal.rx.freq_offset, 0xbf));
	x0_rf_get(dev, RF(0, 22));
	/* the converter's reset: on, off, on */
	x0_rf_bits(dev, RF(0, 73), 0, BIT(7));
	x0_rf_bits(dev, RF(0, 73), BIT(7), 0);
	x0_rf_bits(dev, RF(0, 73), 0, BIT(7));
	x0_rf_bits(dev, RF(0, 4), 0, BIT(7));

	mt76x02_phy_set_rxpath(dev);
	mt76x02_phy_set_txdac(dev);
}
