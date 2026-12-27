/*
 * At which rate to send, for the drivers that leave the choice to the system
 * (ath9k). Of each rate the access point has it is known how often a frame
 * arrived; the frames go out at the one that carries most, then, if it does
 * not arrive, at the second best, the safest and the lowest. Now and then
 * another one is tried.
 */
#include "../include/lx.h"
#include <linux/skbuff.h>
#include <net/mac80211.h>
#include "core.h"
#include "sta.h"

#define RATES	48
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
	int i, k, wide, gi;

	if (t == NULL)
		return (NULL);
	for (i = 0; i < b->n_bitrates; i++)
		if (sta->deflink.supp_rates[band] & BIT(i))
			add(t, i, 0, b->bitrates[i].bitrate);
	if (t->n == 0)
		add(t, 0, 0, b->bitrates[0].bitrate);
	if (ht->ht_supported) {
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
	    (info->control.flags & IEEE80211_TX_CTRL_PORT_CTRL_PROTO))
		return;
	if ((int)jiffies - t->last >= PERIOD) {
		t->last = (int)jiffies;
		judge(t);
	}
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
	if (k < n)
		put(&o[k++], t, t->best, 4);
	if (k < n && t->second != t->best)
		put(&o[k++], t, t->second, 4);
	if (k < n && t->safe != t->second && t->safe != t->best)
		put(&o[k++], t, t->safe, 4);
	if (k < n && t->lowest != t->safe && t->lowest != t->best)
		put(&o[k++], t, t->lowest, 6);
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
			if (t->r[k].idx == o[i].idx && ((t->r[k].flags ^ o[i].flags) & IEEE80211_TX_RC_MCS) == 0) {
				t->r[k].tried += frames * o[i].count;
				if (i == last)
					t->r[k].came += came;
				break;
			}
}
