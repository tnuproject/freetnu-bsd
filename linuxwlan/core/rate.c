/*
 * At which rate to send, for the drivers that leave the choice to the system
 * (ath9k, MediaTek's older cards). Of each rate the access point has it is
 * known how often a frame arrived; the frames go out at the one that carries
 * most, then, if it does not arrive, at the second best, the safest and the
 * lowest. Now and then another one is tried.
 *
 * Some cards have a table of their own for each station: its driver is told
 * when these four change, and a frame has a rate with it only if that is
 * another one.
 */
#include "../include/lx.h"
#include <linux/skbuff.h>
#include <net/mac80211.h>
#include "core.h"
#include "sta.h"

#define RATES	56
#define PERIOD	(hz / 10 > 0 ? hz / 10 : 1)
#define PROBE	20			/* one frame in so many */

struct one {
	uint8_t		idx;
	uint16_t	flags;
	uint32_t	speed;		/* 100 kbit/s */
	uint32_t	tried, came;	/* in this period */
	uint16_t	good;		/* of a thousand */
	uint8_t		known;
};
struct lx_rate {
	int		n;
	struct one	r[RATES];
	int		best, second, safe, lowest;
	int		probe, next;
	int		last;		/* jiffies */
	int		has_table, told;
	struct ieee80211_sta_rates table;	/* (sta->rates points here) */
};

static uint32_t
worth(const struct one *r)
{
	/* what does not arrive half of the time is not worth its number */
	if (r->good < 100)
		return (0);
	return (r->speed * (r->good > 900 ? 900 : r->good));
}

static void
judge(struct lx_rate *t)
{
	struct one *r;
	int i, now;

	for (i = 0; i < t->n; i++) {
		r = &t->r[i];
		if (r->tried == 0)
			continue;
		now = min(1000U, r->came * 1000 / r->tried);
		r->good = r->known ? (r->good * 3 + now) / 4 : now;
		r->known = 1;
		r->tried = r->came = 0;
	}
	t->best = t->second = t->safe = t->lowest;
	for (i = 0; i < t->n; i++) {
		r = &t->r[i];
		if (!r->known)
			continue;
		if (worth(r) > worth(&t->r[t->best])) {
			t->second = t->best;
			t->best = i;
		} else if (i != t->best && worth(r) > worth(&t->r[t->second]))
			t->second = i;
		if (r->good >= 950 ? t->r[t->safe].good < 950 || r->speed > t->r[t->safe].speed : r->good > t->r[t->safe].good)
			t->safe = i;
	}
}

static void
add(struct lx_rate *t, int idx, int flags, uint32_t speed)
{
	if (t->n >= RATES)
		return;
	t->r[t->n].idx = idx;
	t->r[t->n].flags = flags;
	t->r[t->n].speed = speed;
	t->n++;
}

struct lx_rate *
lx_rate_new(struct ieee80211_hw *hw, struct ieee80211_sta *sta, int band)
{
	static const uint16_t mcs[8] = { 65, 130, 195, 260, 390, 520, 585, 650 };
	struct ieee80211_supported_band *b = hw->wiphy->bands[band];
	struct ieee80211_sta_ht_cap *ht = &sta->deflink.ht_cap;
	struct lx_rate *t = kzalloc(sizeof(*t), GFP_KERNEL);
	struct ieee80211_sta_vht_cap *vht = &sta->deflink.vht_cap;
	int i, k, wide, gi, most, flags;

	if (t == NULL)
		return (NULL);
	/*
	 * An aggregate has one of the rates of 802.11n or later, and drivers do
	 * not look whether it has: as on Linux an access point that knows them
	 * gets no others, but for those of 802.11b where the driver says that
	 * it can.
	 */
	for (i = 0; i < b->n_bitrates; i++)
		if ((sta->deflink.supp_rates[band] & BIT(i)) && (!ht->ht_supported ||
		    (band == NL80211_BAND_2GHZ && b->bitrates[i].bitrate <= 110 && b->bitrates[i].bitrate != 60 && b->bitrates[i].bitrate != 90 &&
		    ieee80211_hw_check(hw, SUPPORTS_HT_CCK_RATES))))
			add(t, i, 0, b->bitrates[i].bitrate);
	if (t->n == 0 && !ht->ht_supported)
		add(t, 0, 0, b->bitrates[0].bitrate);
	t->has_table = ieee80211_hw_check(hw, SUPPORTS_RC_TABLE) && hw_ops(hw)->sta_rate_tbl_update != NULL;
	sta->rates = NULL;
	if (vht->vht_supported) {
		/* in tenths of what 20, 40 and 80 MHz carry with one stream */
		static const uint16_t speed[3][10] = {
			{ 65, 130, 195, 260, 390, 520, 585, 650, 780, 0 },
			{ 135, 270, 405, 540, 810, 1080, 1215, 1350, 1620, 1800 },
			{ 293, 585, 878, 1170, 1755, 2340, 2633, 2925, 3510, 3900 },
		};

		wide = sta->deflink.bandwidth >= IEEE80211_STA_RX_BW_80 ? 2 : sta->deflink.bandwidth >= IEEE80211_STA_RX_BW_40 ? 1 : 0;
		gi = wide == 2 ? (vht->cap & IEEE80211_VHT_CAP_SHORT_GI_80) != 0 :
		    (ht->cap & (wide ? IEEE80211_HT_CAP_SGI_40 : IEEE80211_HT_CAP_SGI_20)) != 0;
		flags = IEEE80211_TX_RC_VHT_MCS | (wide == 2 ? IEEE80211_TX_RC_80_MHZ_WIDTH : wide ? IEEE80211_TX_RC_40_MHZ_WIDTH : 0);
		for (i = 0; i < 4 && i < sta->deflink.rx_nss; i++) {
			k = le16_to_cpu(vht->vht_mcs.rx_mcs_map) >> (2 * i) & 3;
			if (k == IEEE80211_VHT_MCS_NOT_SUPPORTED)
				break;
			most = k == IEEE80211_VHT_MCS_SUPPORT_0_7 ? 7 : k == IEEE80211_VHT_MCS_SUPPORT_0_8 ? 8 : 9;
			for (k = 0; k <= most; k++) {
				/* (combinations that do not exist) */
				if (speed[wide][k] == 0 || (wide == 2 && k == 6 && i == 2))
					continue;
				if (gi && k >= 4)
					add(t, i << 4 | k, flags | IEEE80211_TX_RC_SHORT_GI, speed[wide][k] * (i + 1) * 10 / 9);
				else
					add(t, i << 4 | k, flags, speed[wide][k] * (i + 1));
			}
		}
	} else if (ht->ht_supported) {
		wide = sta->deflink.bandwidth >= IEEE80211_STA_RX_BW_40;
		gi = (ht->cap & (wide ? IEEE80211_HT_CAP_SGI_40 : IEEE80211_HT_CAP_SGI_20)) != 0;
		for (i = 0; i < 4; i++)
			for (k = 0; k < 8; k++) {
				uint32_t v = mcs[k] * (i + 1);

				if (!(ht->mcs.rx_mask[i] & BIT(k)))
					continue;
				if (wide)
					v = v * 108 / 52;
				/* the short interval only where there is little to lose */
				if (gi && k >= 4)
					add(t, i * 8 + k, IEEE80211_TX_RC_MCS | IEEE80211_TX_RC_SHORT_GI | (wide ? IEEE80211_TX_RC_40_MHZ_WIDTH : 0), v * 10 / 9);
				else
					add(t, i * 8 + k, IEEE80211_TX_RC_MCS | (wide ? IEEE80211_TX_RC_40_MHZ_WIDTH : 0), v);
			}
	}
	if (t->n == 0)
		add(t, 0, IEEE80211_TX_RC_MCS, mcs[0]);
	for (i = 1; i < t->n; i++)
		if (t->r[i].speed < t->r[t->lowest].speed)
			t->lowest = i;
	/* it begins in the lower middle */
	for (i = 0; i < t->n; i++)
		if (t->r[i].speed <= 240 && t->r[i].speed > t->r[t->best].speed)
			t->best = i;
	t->second = t->safe = t->lowest;
	t->r[t->best].good = 500;
	t->r[t->best].known = t->r[t->lowest].known = 1;
	t->r[t->lowest].good = 1000;
	t->last = (int)jiffies;
	return (t);
}

/* The driver of a card with a table of its own is told, if anything is new. */
static void
tell(struct ieee80211_hw *hw, struct ieee80211_vif *v, struct ieee80211_sta *sta, struct lx_rate *t)
{
	int which[4] = { t->best, t->second, t->safe, t->lowest }, i, k = 0;
	struct ieee80211_sta_rates n;

	memset(&n, 0, sizeof(n));
	for (i = 0; i < 4; i++) {
		if (i > 0 && which[i] == which[i - 1])
			continue;
		n.rate[k].idx = t->r[which[i]].idx;
		n.rate[k].flags = t->r[which[i]].flags;
		n.rate[k].count = n.rate[k].count_cts = n.rate[k].count_rts = 4;
		k++;
	}
	if (k < 4)
		n.rate[k].idx = -1;
	if (t->told && memcmp(&n, &t->table, sizeof(n)) == 0)
		return;
	t->told = 1;
	t->table = n;
	sta->rates = &t->table;
	hw_ops(hw)->sta_rate_tbl_update(hw, v, sta);
}

/* What stations that do not understand a frame have to hear before it. */
static void
protect(struct ieee80211_hw *hw, struct ieee80211_tx_info *info)
{
	struct ieee80211_bss_conf *c = info->control.vif != NULL ? &info->control.vif->bss_conf : NULL;
	struct ieee80211_supported_band *b = hw->wiphy->bands[info->band];
	struct ieee80211_tx_rate *o = info->control.rates;
	const struct ieee80211_rate *r;
	int i;

	info->control.rts_cts_rate_idx = 0;
	if (c == NULL || b == NULL)
		return;
	/* the fastest that everybody there knows, but not above 24 Mbit/s */
	for (i = 0; i < b->n_bitrates; i++)
		if ((c->basic_rates & BIT(i)) && b->bitrates[i].bitrate <= 240 && (!c->use_cts_prot || !(b->bitrates[i].flags & IEEE80211_RATE_ERP_G)))
			info->control.rts_cts_rate_idx = i;
	for (i = 0; i < 4 && o[i].idx >= 0; i++) {
		if (o[i].flags & (IEEE80211_TX_RC_MCS | IEEE80211_TX_RC_VHT_MCS)) {
			if (c->use_cts_prot)
				o[i].flags |= IEEE80211_TX_RC_USE_CTS_PROTECT;
			continue;
		}
		r = &b->bitrates[o[i].idx];
		if (c->use_short_preamble && (r->flags & IEEE80211_RATE_SHORT_PREAMBLE))
			o[i].flags |= IEEE80211_TX_RC_USE_SHORT_PREAMBLE;
		if (c->use_cts_prot && (r->flags & IEEE80211_RATE_ERP_G))
			o[i].flags |= IEEE80211_TX_RC_USE_CTS_PROTECT;
	}
}

static void
put(struct ieee80211_tx_rate *o, const struct lx_rate *t, int i, int count)
{
	o->idx = t->r[i].idx;
	o->flags = t->r[i].flags;
	o->count = count;
}

void
lx_rate_choose(struct ieee80211_hw *hw, struct ieee80211_sta *sta, struct sk_buff *s, struct ieee80211_tx_info *info)
{
	struct ieee80211_tx_rate *o = info->control.rates;
	struct ieee80211_hdr *h = (struct ieee80211_hdr *)s->data;
	struct lx_rate *t = sta != NULL ? MSTA(sta)->rate : NULL;
	int i, n = min_t(int, max(hw->max_rates, 1), 4), k = 0, one;

	for (i = 0; i < 4; i++) {
		o[i].idx = -1;
		o[i].count = 0;
		o[i].flags = 0;
	}
	/* (without the slow rates of 2.4 GHz the first of the others) */
	o[0].idx = 0;
	o[0].count = 4;
	if ((info->flags & IEEE80211_TX_CTL_NO_CCK_RATE) && info->band == NL80211_BAND_2GHZ && hw->wiphy->bands[NL80211_BAND_2GHZ] != NULL)
		for (i = 0; i < hw->wiphy->bands[NL80211_BAND_2GHZ]->n_bitrates; i++)
			if (hw->wiphy->bands[NL80211_BAND_2GHZ]->bitrates[i].bitrate == 60)
				o[0].idx = i;
	if (t == NULL || !ieee80211_is_data_present(h->frame_control) || is_multicast_ether_addr(h->addr1) ||
	    (info->control.flags & IEEE80211_TX_CTRL_PORT_CTRL_PROTO)) {
		protect(hw, info);
		return;
	}
	if ((int)jiffies - t->last >= PERIOD) {
		t->last = (int)jiffies;
		judge(t);
	}
	if (sta->deflink.ht_cap.cap & hw->wiphy->bands[info->band]->ht_cap.cap & IEEE80211_HT_CAP_LDPC_CODING)
		info->flags |= IEEE80211_TX_CTL_LDPC;
	if (t->has_table)
		tell(hw, info->control.vif, sta, t);
	if (++t->probe >= PROBE && t->n > 2 && n > 1) {
		t->probe = 0;
		/* one that could be better than the best, or is just below it */
		for (i = 0; i < t->n; i++) {
			one = t->next = (t->next + 1) % t->n;
			if (one != t->best && t->r[one].speed * 10 >= t->r[t->best].speed * 7 && t->r[one].speed <= t->r[t->best].speed * 3) {
				put(&o[k++], t, one, 1);
				info->flags |= IEEE80211_TX_CTL_RATE_CTRL_PROBE;
				break;
			}
		}
	}
	if (t->has_table) {
		if (k == 0) {
			o[0].idx = -1;		/* by the table */
			o[0].count = 0;
		}
		protect(hw, info);
		return;
	}
	if (k < n)
		put(&o[k++], t, t->best, 4);
	if (k < n && t->second != t->best)
		put(&o[k++], t, t->second, 4);
	if (k < n && t->safe != t->second && t->safe != t->best)
		put(&o[k++], t, t->safe, 4);
	if (k < n && t->lowest != t->safe && t->lowest != t->best)
		put(&o[k++], t, t->lowest, 6);
	protect(hw, info);
}

void
lx_rate_result(struct ieee80211_sta *sta, struct ieee80211_tx_info *info)
{
	struct ieee80211_tx_rate *o = info->status.rates;
	struct lx_rate *t = sta != NULL ? MSTA(sta)->rate : NULL;
	int i, k, last = -1, frames = 1, came = (info->flags & IEEE80211_TX_STAT_ACK) != 0;

	if (t == NULL || (info->flags & IEEE80211_TX_CTL_NO_ACK))
		return;
	if (info->flags & IEEE80211_TX_STAT_AMPDU) {
		frames = info->status.ampdu_len;
		came = info->status.ampdu_ack_len;
	} else if (info->flags & IEEE80211_TX_CTL_AMPDU)
		return;		/* the one that tells of all of them comes apart */
	for (i = 0; i < 4 && o[i].idx >= 0 && o[i].count > 0; i++)
		last = i;
	for (i = 0; i <= last; i++)
		for (k = 0; k < t->n; k++)
			if (t->r[k].idx == o[i].idx && ((t->r[k].flags ^ o[i].flags) & (IEEE80211_TX_RC_MCS | IEEE80211_TX_RC_VHT_MCS)) == 0) {
				t->r[k].tried += frames * o[i].count;
				if (i == last)
					t->r[k].came += came;
				break;
			}
}
