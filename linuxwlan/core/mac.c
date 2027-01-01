/*
 * What Linux's mac80211 is for a wireless driver, as far as a station of an
 * access point needs it: written for this layer from what the drivers call
 * and expect, on top of the declarations FreeBSD has for the same purpose
 * (include/net). The protocol itself is OpenBSD's net80211 (net.c).
 *
 * Every call into the driver that configures something is made with the
 * wiphy's lock held, as by Linux.
 */
#include "../include/lx.h"
#include <sys/proc.h>
#include <linux/skbuff.h>
#include <linux/workqueue.h>
#include <linux/interrupt.h>
#include <linux/netdevice.h>
#include <net/mac80211.h>
#include <freetnu.h>
#include "core.h"
#include "bridge.h"
#include "sta.h"

#define TXQS		(IEEE80211_NUM_TIDS + 1)
#define ROOM_FULL	512	/* frames that wait for the driver */
#define ROOM_AGAIN	256
#define NKEYS		5	/* the pairwise one and four of the group */
#define SCAN_ACTIVE	50	/* ms */
#define SCAN_PASSIVE	120
#define SCAN_HOME	110		/* with the access point in between: one of its beacons */

struct mtxq {
	struct list_head	 link;		/* in m->ready[ac] */
	struct sk_buff_head	 q;
	int			 listed;
	unsigned int		 round;
	int			 ampdu;		/* 1: goes in A-MPDUs */
	int			 held;		/* an agreement is being made: nothing goes out */
	unsigned int		 since;		/* frames without an agreement */
	struct ieee80211_txq	 txq;		/* the last one */
};
#define MTXQ(t)	container_of(t, struct mtxq, txq)

struct lxm {
	struct ieee80211_hw	 hw;
	const struct ieee80211_ops *ops;
	struct device		*dev;
	struct lxn		*net;
	struct workqueue_struct	*wq;		/* ieee80211_queue_work() */
	struct ieee80211_vif	*vif;		/* while started */
	int			 vif_known;	/* the driver has it */
	struct ieee80211_sta	*sta;		/* while joined */
	enum ieee80211_sta_state sta_state;
	int			 sta_known;	/* the driver has it */
	struct ieee80211_chanctx_conf *ctx;
	struct cfg80211_chan_def home;		/* where the access point is */
	int			 on_channel;
	int			 started, dead;
	int			 restarting;	/* the firmware is new and does not know the access point yet: no data for it */
	uint16_t		 rx_blocks;	/* by tid: agreements in which frames come */
	int			 prepared;	/* the driver stays on the channel for this kind of frame */
	unsigned int		 filter;

	struct ieee80211_scan_request *scan;	/* the one in progress */
	struct cfg80211_ssid	 scan_ssid[2];
	uint8_t			*scan_ies;	/* of both bands, one after the other */
	uint16_t		 scan_ies_len[2];
	uint16_t		 scan_freq[64];
	int			 scan_nfreq, scan_next, scan_nssid;
	int			 scanning, scan_stop;
	int			 scans_here;	/* not by the card itself, or not always */
	int			 away;		/* on another channel, for a scan: what is to be sent waits */
	struct work_struct	 scan_work;

	struct {
		struct ieee80211_key_conf *k;
		int		 hw;
		uint64_t	 rsc[IEEE80211_NUM_TIDS + 1];
	} keys[NKEYS];

	struct list_head	 ready[IEEE80211_NUM_ACS];
	unsigned int		 round[IEEE80211_NUM_ACS];
	unsigned long		 stopped;	/* queues of the hardware */
	int			 waiting;	/* frames in all the mtxq */
	int			 full;
	int			 wants_ba;	/* the driver leaves asking for agreements to us */
	struct work_struct	 run_queues;
	struct sk_buff_head	 came;		/* ieee80211_rx_irqsafe() */
	struct tasklet_struct	 take;

	struct list_head	 works;		/* wiphy_work */
	struct work_struct	 works_run;
	struct wiphy_work	*work_now;
	struct work_struct	 again;
	struct delayed_work	 rfkill;
	int			 rfkill_poll;
	struct lx_bss		 bss;
	struct ieee80211_rx_status last;	/* of the last data frame */
	unsigned long		 last_beacon;	/* ticks */
	struct wiphy		 wiphy;		/* its private part follows: none */
};

int linuxkpi_debug_80211;
const struct cfg80211_ops linuxkpi_mac80211cfgops;

static struct lxm *hw_m(struct ieee80211_hw *hw) { return (container_of(hw, struct lxm, hw)); }
const struct ieee80211_ops *hw_ops(struct ieee80211_hw *hw) { return (hw_m(hw)->ops); }
static struct lxm *wiphy_m(struct wiphy *w) { return (container_of(w, struct lxm, wiphy)); }

#define LOCK(m)		rw_enter_write(&(m)->wiphy.mtx)
#define UNLOCK(m)	rw_exit_write(&(m)->wiphy.mtx)

/* ---- a card ---- */

static void works_run(struct work_struct *);
static void scan_run(struct work_struct *);
static void again_run(struct work_struct *);
static void rfkill_run(struct work_struct *);
static void queues_run(struct work_struct *);
static void came_run(struct tasklet_struct *);

struct ieee80211_hw *
linuxkpi_ieee80211_alloc_hw(size_t priv, const struct ieee80211_ops *ops)
{
	struct lxm *m;
	int i;

	m = kzalloc(roundup2(sizeof(*m), CACHE_LINE_SIZE) + priv, GFP_KERNEL);
	if (m == NULL)
		return (NULL);
	m->ops = ops;
	m->prepared = -1;
	m->hw.priv = (char *)m + roundup2(sizeof(*m), CACHE_LINE_SIZE);
	m->hw.wiphy = &m->wiphy;
	m->hw.queues = 1;
	m->hw.max_rates = 1;
	m->hw.max_tx_aggregation_subframes = 64;
	m->hw.max_rx_aggregation_subframes = 64;
	m->hw.offchannel_tx_hw_queue = IEEE80211_INVAL_HW_QUEUE;
	m->hw.conf.listen_interval = 5;
	rw_init(&m->wiphy.mtx, "wiphy");
	m->wiphy.rts_threshold = m->wiphy.frag_threshold = (uint32_t)-1;
	m->wiphy.retry_short = 7;
	m->wiphy.retry_long = 4;
	m->hw.conf.short_frame_max_tx_count = m->wiphy.retry_short;
	m->hw.conf.long_frame_max_tx_count = m->wiphy.retry_long;
	INIT_LIST_HEAD(&m->wiphy.wdev_list);
	INIT_LIST_HEAD(&m->works);
	INIT_WORK(&m->works_run, works_run);
	INIT_WORK(&m->scan_work, scan_run);
	INIT_WORK(&m->again, again_run);
	INIT_DELAYED_WORK(&m->rfkill, rfkill_run);
	INIT_WORK(&m->run_queues, queues_run);
	skb_queue_head_init(&m->came);
	tasklet_setup(&m->take, came_run);
	for (i = 0; i < IEEE80211_NUM_ACS; i++)
		INIT_LIST_HEAD(&m->ready[i]);
	m->wq = alloc_ordered_workqueue("lxmac", 0);
	if (m->wq == NULL) {
		kfree(m);
		return (NULL);
	}
	return (&m->hw);
}

struct ieee80211_hw *linuxkpi_wiphy_to_ieee80211_hw(struct wiphy *w) { return (&wiphy_m(w)->hw); }

/* The memory goes with wiphy_free(), which ieee80211_free_hw() calls next. */
void
linuxkpi_ieee80211_iffree(struct ieee80211_hw *hw)
{
	struct lxm *m = hw_m(hw);

	m->dead = 1;
	cancel_work_sync(&m->works_run);
	cancel_work_sync(&m->again);
	m->rfkill_poll = 0;
	cancel_delayed_work_sync(&m->rfkill);
	cancel_work_sync(&m->run_queues);
	tasklet_kill(&m->take);
	skb_queue_purge(&m->came);
	destroy_workqueue(m->wq);
	m->wq = NULL;
}

void linuxkpi_wiphy_free(struct wiphy *w) { kfree(wiphy_m(w)); }
struct wiphy *linuxkpi_wiphy_new(const struct cfg80211_ops *o, size_t n) { return (NULL); }	/* (drivers without mac80211) */
void linuxkpi_set_ieee80211_dev(struct ieee80211_hw *hw) { hw_m(hw)->dev = hw->wiphy->dev; }

/*
 * Without knowing the country: what may be used nearly everywhere. Where
 * only listening is certain to be allowed, only listening; an access point
 * that is heard there has the say.
 */
static void
allowed(struct wiphy *w, struct ieee80211_channel *c)
{
	uint32_t f = c->center_freq;
	int most = 20;

	c->orig_flags = c->flags;
	if (f >= 2467 && f <= 2484)
		c->flags |= IEEE80211_CHAN_NO_IR;
	if (f == 2484)
		c->flags |= IEEE80211_CHAN_NO_HT40;
	if (f > 5000 && f < 5900)
		c->flags |= IEEE80211_CHAN_NO_IR;
	if (f >= 5250 && f <= 5730)
		c->flags |= IEEE80211_CHAN_RADAR;
	if (f == 5845 || f == 5865 || f == 5885 || f >= 5900)
		c->flags |= IEEE80211_CHAN_DISABLED;
	c->max_reg_power = most;
	c->orig_mpwr = c->max_power;
	if (c->max_power <= 0 || c->max_power > most)
		c->max_power = most;
}

int
linuxkpi_80211_wiphy_register(struct wiphy *w)
{
	struct ieee80211_supported_band *b;
	struct regulatory_request r;
	int i, k;

	for (i = 0; i < NUM_NL80211_BANDS; i++)
		if ((b = w->bands[i]) != NULL)
			for (k = 0; k < b->n_channels; k++) {
				b->band = i;
				b->channels[k].band = i;
				allowed(w, &b->channels[k]);
			}
	if (w->reg_notifier != NULL) {
		memset(&r, 0, sizeof(r));
		r.initiator = NL80211_REGDOM_SET_BY_CORE;
		r.alpha2[0] = r.alpha2[1] = '0';
		w->reg_notifier(w, &r);
	}
	return (0);
}

int
linuxkpi_regulatory_set_wiphy_regd_sync(struct wiphy *w, struct linuxkpi_ieee80211_regdomain *r)
{
	return (0);
}

struct linuxkpi_ieee80211_regdomain *
lkpi_get_linuxkpi_ieee80211_regdomain(size_t n)
{
	struct linuxkpi_ieee80211_regdomain *r = kzalloc(sizeof(*r) + n * sizeof(r->reg_rules[0]), GFP_KERNEL);

	if (r != NULL) {
		r->alpha2[0] = r->alpha2[1] = '0';
		r->n_reg_rules = n;
	}
	return (r);
}

uint32_t
linuxkpi_ieee80211_channel_to_frequency(uint32_t c, enum nl80211_band b)
{
	switch (b) {
	case NL80211_BAND_2GHZ:
		return (c == 14 ? 2484 : c > 0 && c < 14 ? 2407 + 5 * c : 0);
	case NL80211_BAND_5GHZ:
		return (c >= 182 && c <= 196 ? 4000 + 5 * c : 5000 + 5 * c);
	case NL80211_BAND_6GHZ:
		return (c == 2 ? 5935 : 5950 + 5 * c);
	default:
		return (0);
	}
}

uint32_t
linuxkpi_ieee80211_frequency_to_channel(uint32_t f, uint32_t flags)
{
	if (f == 2484)
		return (14);
	if (f < 2484)
		return (f > 2407 ? (f - 2407) / 5 : 0);
	if (f >= 4910 && f <= 4980)
		return ((f - 4000) / 5);
	if (f < 5925)
		return ((f - 5000) / 5);
	if (f == 5935)
		return (2);
	return ((f - 5950) / 5);
}

struct linuxkpi_ieee80211_channel *
linuxkpi_ieee80211_get_channel(struct wiphy *w, uint32_t f)
{
	int i, k;

	for (i = 0; i < NUM_NL80211_BANDS; i++)
		if (w->bands[i] != NULL)
			for (k = 0; k < w->bands[i]->n_channels; k++)
				if (w->bands[i]->channels[k].center_freq == f)
					return (&w->bands[i]->channels[k]);
	return (NULL);
}


/* The network that is being joined: all that is asked of it is whether it is a protected one. */
struct cfg80211_bss *
linuxkpi_cfg80211_get_bss(struct wiphy *w, struct linuxkpi_ieee80211_channel *c, const uint8_t *b, const uint8_t *s, size_t n, enum ieee80211_bss_type t, enum ieee80211_privacy p)
{
	static uint8_t rsn[] = { WLAN_EID_RSN, 2, 1, 0 };
	static struct cfg80211_bss_ies some = { rsn, sizeof(rsn) }, none = { rsn, 0 };
	static struct cfg80211_bss known;
	struct lxm *m = wiphy_m(w);

	if (m->sta == NULL || (b != NULL && memcmp(b, m->bss.bssid, 6) != 0))
		return (NULL);
	known.ies = known.beacon_ies = m->bss.rsn ? &some : &none;
	return (&known);
}
void linuxkpi_cfg80211_put_bss(struct wiphy *w, struct cfg80211_bss *b) { }
void linuxkpi_cfg80211_bss_flush(struct wiphy *w) { }

/* In 100 kbit/s. */
uint32_t
linuxkpi_cfg80211_calculate_bitrate(struct rate_info *r)
{
	/* data bits of a symbol for one stream at 20 MHz */
	static const uint16_t ht[8] = { 26, 52, 78, 104, 156, 208, 234, 260 };
	static const uint16_t vht[12] = { 26, 52, 78, 104, 156, 208, 234, 260, 312, 347, 390, 434 };
	static const uint16_t he[14] = { 117, 234, 351, 468, 702, 936, 1053, 1170, 1404, 1560, 1755, 1950, 2106, 2340 };
	uint32_t v, tones;
	int mcs = r->mcs, nss = max_t(int, r->nss, 1);

	if (r->flags & RATE_INFO_FLAGS_MCS) {
		nss = mcs / 8 + 1;
		mcs &= 7;
		v = ht[mcs] * 25 * nss;			/* with 800 ns: bits / 4 us */
		v = v / 10;
		if (r->bw == RATE_INFO_BW_40)
			v = v * 108 / 52;
	} else if (r->flags & RATE_INFO_FLAGS_VHT_MCS) {
		if (mcs > 11)
			return (0);
		v = vht[mcs] * 25 * nss / 10;
		tones = r->bw == RATE_INFO_BW_160 ? 468 : r->bw == RATE_INFO_BW_80 ? 234 : r->bw == RATE_INFO_BW_40 ? 108 : 52;
		v = v * tones / 52;
	} else if (r->flags & (RATE_INFO_FLAGS_HE_MCS | RATE_INFO_FLAGS_EHT_MCS)) {
		if (mcs > 13)
			return (0);
		tones = r->bw == RATE_INFO_BW_160 ? 1960 : r->bw == RATE_INFO_BW_80 ? 980 : r->bw == RATE_INFO_BW_40 ? 468 : 234;
		/* a symbol of 12.8 us and 0.8, 1.6 or 3.2 between them */
		v = (uint32_t)((uint64_t)he[mcs] * nss * tones * 10 / 234 / (r->he_gi == 2 ? 160 : r->he_gi == 1 ? 144 : 136) * 10);
		return (v);
	} else
		return (r->legacy);
	if (r->flags & RATE_INFO_FLAGS_SHORT_GI)
		v = v * 10 / 9;
	return (v);
}

/* ---- work under the wiphy's lock ---- */

static void
works_run(struct work_struct *w)
{
	struct lxm *m = container_of(w, struct lxm, works_run);
	struct wiphy_work *k;

	while (!list_empty(&m->works)) {
		LOCK(m);
		if (!list_empty(&m->works)) {
			k = list_first_entry(&m->works, struct wiphy_work, entry);
			list_del_init(&k->entry);
			m->work_now = k;
			k->fn(&m->wiphy, k);
			m->work_now = NULL;
		}
		UNLOCK(m);
	}
}

void
linuxkpi_wiphy_work_queue(struct wiphy *w, struct wiphy_work *k)
{
	struct lxm *m = wiphy_m(w);

	if (!list_empty(&k->entry))
		return;
	list_add_tail(&k->entry, &m->works);
	schedule_work(&m->works_run);
}

/* (with the lock held: it does not run now) */
void
linuxkpi_wiphy_work_cancel(struct wiphy *w, struct wiphy_work *k)
{
	if (k->fn != NULL && !list_empty(&k->entry))
		list_del_init(&k->entry);
}

void
linuxkpi_wiphy_work_flush(struct wiphy *w, struct wiphy_work *k)
{
	struct lxm *m = wiphy_m(w);
	struct wiphy_work *one;

	/* the caller has the lock: what waits is done here */
	while (!list_empty(&m->works)) {
		if (k != NULL && list_empty(&k->entry))
			return;
		one = list_first_entry(&m->works, struct wiphy_work, entry);
		list_del_init(&one->entry);
		one->fn(w, one);
	}
}

void
lkpi_wiphy_delayed_work_timer(struct timeout *t)
{
	struct wiphy_delayed_work *d = container_of(t, struct wiphy_delayed_work, timer);

	linuxkpi_wiphy_work_queue(d->wiphy, &d->work);
}

static void dwork_time(void *a) { struct wiphy_delayed_work *d = a; linuxkpi_wiphy_work_queue(d->wiphy, &d->work); }

void
linuxkpi_wiphy_delayed_work_queue(struct wiphy *w, struct wiphy_delayed_work *d, unsigned long ticks)
{
	d->wiphy = w;
	timeout_del(&d->timer);
	if (ticks == 0) {
		linuxkpi_wiphy_work_queue(w, &d->work);
		return;
	}
	timeout_set(&d->timer, dwork_time, d);
	timeout_add(&d->timer, (int)min(ticks, 0x7fffffffUL));
}

void
linuxkpi_wiphy_delayed_work_cancel(struct wiphy *w, struct wiphy_delayed_work *d)
{
	if (d->work.fn == NULL)
		return;
	timeout_del(&d->timer);
	linuxkpi_wiphy_work_cancel(w, &d->work);
}

void
linuxkpi_wiphy_delayed_work_flush(struct wiphy *w, struct wiphy_delayed_work *d)
{
	if (timeout_del(&d->timer))
		linuxkpi_wiphy_work_queue(w, &d->work);
	linuxkpi_wiphy_work_flush(w, &d->work);
}

void linuxkpi_ieee80211_queue_work(struct ieee80211_hw *hw, struct work_struct *w) { if (hw_m(hw)->wq != NULL) queue_work(hw_m(hw)->wq, w); }
void linuxkpi_ieee80211_queue_delayed_work(struct ieee80211_hw *hw, struct delayed_work *w, int t) { if (hw_m(hw)->wq != NULL) queue_delayed_work(hw_m(hw)->wq, w, t); }

/* ---- the channel ---- */

static int
hw_config(struct lxm *m, u32 what)
{
	int e;

	if (m->ops->config == NULL)
		return (0);
	e = m->ops->config(&m->hw, -1, what);
	if (e != 0)
		printf("%s: configuration %#x: error %d\n", dev_name(m->dev), what, e);
	return (e);
}

static void
conf_channel(struct lxm *m, const struct cfg80211_chan_def *d)
{
	m->hw.conf.chandef = *d;
	m->hw.conf.power_level = d->chan->max_power;
}

/* For drivers that know one channel only: they give these as their own. */
int
ieee80211_emulate_add_chanctx(struct ieee80211_hw *hw, struct ieee80211_chanctx_conf *c)
{
	struct lxm *m = hw_m(hw);

	conf_channel(m, &c->def);
	m->hw.conf.radar_enabled = c->radar_enabled;
	return (hw_config(m, IEEE80211_CONF_CHANGE_CHANNEL | IEEE80211_CONF_CHANGE_POWER));
}

void
ieee80211_emulate_remove_chanctx(struct ieee80211_hw *hw, struct ieee80211_chanctx_conf *c)
{
	hw->conf.radar_enabled = false;
}

void
ieee80211_emulate_change_chanctx(struct ieee80211_hw *hw, struct ieee80211_chanctx_conf *c, uint32_t what)
{
	struct lxm *m = hw_m(hw);

	conf_channel(m, &c->def);
	hw_config(m, IEEE80211_CONF_CHANGE_CHANNEL);
}

int
ieee80211_emulate_switch_vif_chanctx(struct ieee80211_hw *hw, struct ieee80211_vif_chanctx_switch *v, int n, enum ieee80211_chanctx_switch_mode mode)
{
	if (n > 0)
		ieee80211_emulate_change_chanctx(hw, v[0].new_ctx, 0);
	return (0);
}

static int
chandef_of(struct lxm *m, struct cfg80211_chan_def *d, int freq, int width, int center)
{
	memset(d, 0, sizeof(*d));
	d->chan = linuxkpi_ieee80211_get_channel(&m->wiphy, freq);
	if (d->chan == NULL)
		return (-EINVAL);
	d->center_freq1 = center;
	switch (width) {
	case 160: d->width = NL80211_CHAN_WIDTH_160; break;
	case 80: d->width = NL80211_CHAN_WIDTH_80; break;
	case 40: d->width = NL80211_CHAN_WIDTH_40; break;
	case 20: d->width = NL80211_CHAN_WIDTH_20; d->center_freq1 = freq; break;
	default: d->width = NL80211_CHAN_WIDTH_20_NOHT; d->center_freq1 = freq; break;
	}
	return (0);
}

static int
width_of(const struct lx_bss *b)
{
	return (b->ht == 0 && !b->has_he ? 0 : b->width);
}

static int
channel_on(struct lxm *m, const struct lx_bss *b)
{
	struct ieee80211_chanctx_conf *c;
	int e;

	if (chandef_of(m, &m->home, b->freq, width_of(b), b->center) != 0)
		return (-EINVAL);
	c = kzalloc(sizeof(*c) + m->hw.chanctx_data_size, GFP_KERNEL);
	if (c == NULL)
		return (-ENOMEM);
	c->def = c->min_def = c->ap = m->home;
	c->rx_chains_static = 1;
	c->rx_chains_dynamic = max(1, hweight8(m->wiphy.available_antennas_rx));
	if (c->rx_chains_dynamic == 1)
		c->rx_chains_dynamic = 2;
	if (m->ops->add_chanctx != NULL)
		e = m->ops->add_chanctx(&m->hw, c);
	else
		e = ieee80211_emulate_add_chanctx(&m->hw, c);
	if (e != 0) {
		kfree(c);
		return (e);
	}
	m->ctx = c;
	m->vif->bss_conf.chanreq.oper = m->home;
	rcu_assign_pointer(m->vif->bss_conf.chanctx_conf, c);
	if (m->ops->assign_vif_chanctx != NULL &&
	    (e = m->ops->assign_vif_chanctx(&m->hw, m->vif, &m->vif->bss_conf, c)) != 0) {
		m->vif->bss_conf.chanctx_conf = NULL;
		m->ops->remove_chanctx(&m->hw, c);
		m->ctx = NULL;
		kfree(c);
		return (e);
	}
	m->on_channel = 1;
	return (0);
}

static void
channel_off(struct lxm *m, int tell)
{
	struct ieee80211_chanctx_conf *c = m->ctx;

	if (c == NULL)
		return;
	if (tell && m->ops->unassign_vif_chanctx != NULL)
		m->ops->unassign_vif_chanctx(&m->hw, m->vif, &m->vif->bss_conf, c);
	rcu_assign_pointer(m->vif->bss_conf.chanctx_conf, NULL);
	m->ctx = NULL;
	m->on_channel = 0;
	if (tell && m->ops->remove_chanctx != NULL)
		m->ops->remove_chanctx(&m->hw, c);
	synchronize_rcu();
	kfree(c);
}

/* ---- telling the driver what has changed ---- */

#define OF_THE_VIF	(BSS_CHANGED_ASSOC | BSS_CHANGED_IDLE | BSS_CHANGED_PS | BSS_CHANGED_IBSS | BSS_CHANGED_ARP_FILTER | BSS_CHANGED_SSID | BSS_CHANGED_MLD_VALID_LINKS | BSS_CHANGED_MLD_TTLM)

static void
changed(struct lxm *m, u64 what)
{
	if (what == 0)
		return;
	if (m->ops->vif_cfg_changed != NULL && (what & OF_THE_VIF))
		m->ops->vif_cfg_changed(&m->hw, m->vif, what & OF_THE_VIF);
	if (m->ops->link_info_changed != NULL && (what & ~OF_THE_VIF))
		m->ops->link_info_changed(&m->hw, m->vif, &m->vif->bss_conf, what & ~OF_THE_VIF);
	if (m->ops->bss_info_changed != NULL)
		m->ops->bss_info_changed(&m->hw, m->vif, &m->vif->bss_conf, what);
}

static void
set_filter(struct lxm *m, unsigned int f)
{
	unsigned int all = f;
	struct netdev_hw_addr_list l;
	u64 groups = 0;

	if (m->ops->configure_filter == NULL)
		return;
	if (m->ops->prepare_multicast != NULL) {
		/* more groups than any card can tell apart: it takes them all */
		INIT_LIST_HEAD(&l.list);
		l.count = INT_MAX;
		groups = m->ops->prepare_multicast(&m->hw, &l);
	}
	m->ops->configure_filter(&m->hw, m->filter ^ f, &all, groups);
	m->filter = all;
}

/* ours: best effort, background, video, voice; theirs begins with voice */
static const uint8_t ac_of[4] = { IEEE80211_AC_BE, IEEE80211_AC_BK, IEEE80211_AC_VI, IEEE80211_AC_VO };

static void
set_queues(struct lxm *m, const struct lx_ac *a)
{
	static const struct lx_ac plain[4] = { { 15, 1023, 0, 3 }, { 15, 1023, 0, 7 }, { 7, 15, 94, 2 }, { 3, 7, 47, 2 } };
	struct ieee80211_tx_queue_params p;
	int i, e;

	if (m->ops->conf_tx == NULL || m->hw.queues < IEEE80211_NUM_ACS)
		return;
	if (a == NULL)
		a = plain;
	for (i = 0; i < 4; i++) {
		memset(&p, 0, sizeof(p));
		p.cw_min = a[i].cwmin;
		p.cw_max = a[i].cwmax;
		p.txop = a[i].txop;
		p.aifs = a[i].aifs;
		p.acm = a[i].acm;
		e = m->ops->conf_tx(&m->hw, m->vif, 0, ac_of[i], &p);
		if (e != 0)
			printf("%s: parameters of queue %d: error %d\n", dev_name(m->dev), i, e);
	}
}

/* ---- queues of frames ---- */

static void
txq_init(struct lxm *m, struct mtxq *q, struct ieee80211_sta *sta, int tid)
{
	INIT_LIST_HEAD(&q->link);
	skb_queue_head_init(&q->q);
	q->txq.vif = m->vif;
	q->txq.sta = sta;
	q->txq.tid = tid;
	q->txq.ac = tid == IEEE80211_NUM_TIDS ? IEEE80211_AC_VO :
	    tid == 1 || tid == 2 ? IEEE80211_AC_BK : tid == 4 || tid == 5 ? IEEE80211_AC_VI :
	    tid == 6 || tid == 7 ? IEEE80211_AC_VO : IEEE80211_AC_BE;
}

static size_t txq_size(struct lxm *m) { return (roundup2(sizeof(struct mtxq) + m->hw.txq_data_size, CACHE_LINE_SIZE)); }

static void
txq_empty(struct lxm *m, struct ieee80211_txq *t)
{
	struct mtxq *q;
	struct sk_buff *s;

	if (t == NULL)
		return;
	q = MTXQ(t);
	while ((s = __skb_dequeue(&q->q)) != NULL) {
		m->waiting--;
		kfree_skb(s);
	}
	if (q->listed) {
		list_del_init(&q->link);
		q->listed = 0;
	}
}

static void
room_again(struct lxm *m)
{
	if (m->full && m->waiting < ROOM_AGAIN && !m->dead && !m->away) {
		m->full = 0;
		if (m->net != NULL)
			lxn_room(m->net);
	}
}

static int blocked(struct lxm *m, int q) { return (m->away || (m->stopped & (1UL << q))); }

struct sk_buff *
linuxkpi_ieee80211_tx_dequeue(struct ieee80211_hw *hw, struct ieee80211_txq *t)
{
	struct lxm *m = hw_m(hw);
	struct mtxq *q = MTXQ(t);
	struct ieee80211_tx_info *info;
	struct sk_buff *s;

	if (q->held || m->restarting || blocked(m, t->vif->hw_queue[t->ac]))
		return (NULL);
	if ((s = __skb_dequeue(&q->q)) == NULL)
		return (NULL);
	m->waiting--;
	info = IEEE80211_SKB_CB(s);
	/* (net80211 numbers what it made before the agreement on its own, and not as QoS data: such a frame goes alone) */
	if (q->ampdu && ieee80211_is_data_qos(((struct ieee80211_hdr *)s->data)->frame_control) &&
	    !(info->control.flags & IEEE80211_TX_CTRL_PORT_CTRL_PROTO))
		info->flags |= IEEE80211_TX_CTL_AMPDU;
	room_again(m);
	return (s);
}

void
linuxkpi_ieee80211_txq_get_depth(struct ieee80211_txq *t, unsigned long *frames, unsigned long *bytes)
{
	struct mtxq *q = MTXQ(t);
	struct sk_buff *s;
	unsigned long n = 0;

	if (frames != NULL)
		*frames = skb_queue_len(&q->q);
	if (bytes != NULL) {
		skb_queue_walk(&q->q, s)
			n += s->len;
		*bytes = n;
	}
}

void
linuxkpi_ieee80211_txq_schedule_start(struct ieee80211_hw *hw, uint8_t ac)
{
	hw_m(hw)->round[ac]++;
}

/* Each once in a round. */
struct ieee80211_txq *
linuxkpi_ieee80211_next_txq(struct ieee80211_hw *hw, uint8_t ac)
{
	struct lxm *m = hw_m(hw);
	struct mtxq *q;

	if (list_empty(&m->ready[ac]))
		return (NULL);
	q = list_first_entry(&m->ready[ac], struct mtxq, link);
	if (q->round == m->round[ac])
		return (NULL);
	q->round = m->round[ac];
	list_del_init(&q->link);
	q->listed = 0;
	return (&q->txq);
}

void
linuxkpi_ieee80211_schedule_txq(struct ieee80211_hw *hw, struct ieee80211_txq *t, bool even_empty)
{
	struct lxm *m = hw_m(hw);
	struct mtxq *q = MTXQ(t);

	if (q->listed || (!even_empty && skb_queue_empty(&q->q)))
		return;
	list_add_tail(&q->link, &m->ready[t->ac]);
	q->listed = 1;
}

static void
drv_tx(struct lxm *m, struct ieee80211_sta *sta, struct sk_buff *s)
{
	struct ieee80211_tx_control c;

	memset(&c, 0, sizeof(c));
	c.sta = sta;
	/* (a reader, as in Linux: it does not sleep on the way) */
	rcu_read_lock();
	m->ops->tx(&m->hw, &c, s);
	rcu_read_unlock();
}

/* For drivers without queues of their own: they give this as theirs. */
void
linuxkpi_ieee80211_handle_wake_tx_queue(struct ieee80211_hw *hw, struct ieee80211_txq *t)
{
	struct lxm *m = hw_m(hw);
	struct sk_buff *s;

	while (!blocked(m, t->vif->hw_queue[t->ac]) &&
	    (s = linuxkpi_ieee80211_tx_dequeue(hw, t)) != NULL)
		drv_tx(m, t->sta, s);
}

static void
wake(struct lxm *m, struct ieee80211_txq *t)
{
	struct mtxq *q;

	if (t == NULL)
		return;
	q = MTXQ(t);
	if (q->held || skb_queue_empty(&q->q) || blocked(m, t->vif->hw_queue[t->ac]))
		return;
	/* for those that ask with ieee80211_next_txq() */
	linuxkpi_ieee80211_schedule_txq(&m->hw, t, false);
	rcu_read_lock();
	m->ops->wake_tx_queue(&m->hw, t);
	rcu_read_unlock();
}

static void
queues_run(struct work_struct *w)
{
	struct lxm *m = container_of(w, struct lxm, run_queues);
	int i;

	for (i = 0; i < TXQS && m->sta != NULL; i++)
		wake(m, m->sta->txq[i]);
	room_again(m);
}

void linuxkpi_ieee80211_stop_queue(struct ieee80211_hw *hw, int q) { hw_m(hw)->stopped |= 1UL << q; }
int linuxkpi_ieee80211_queue_stopped(struct ieee80211_hw *hw, int q) { return ((hw_m(hw)->stopped >> q) & 1); }
void linuxkpi_ieee80211_stop_queues(struct ieee80211_hw *hw) { hw_m(hw)->stopped = ~0UL; }

void
linuxkpi_ieee80211_wake_queue(struct ieee80211_hw *hw, int q)
{
	struct lxm *m = hw_m(hw);

	if (!(m->stopped & (1UL << q)))
		return;
	m->stopped &= ~(1UL << q);
	schedule_work(&m->run_queues);
}

void
linuxkpi_ieee80211_wake_queues(struct ieee80211_hw *hw)
{
	struct lxm *m = hw_m(hw);

	if (m->stopped == 0)
		return;
	m->stopped = 0;
	schedule_work(&m->run_queues);
}

/* What has been sent, or could not be. */
static void
result(struct lxm *m, struct ieee80211_sta *sta, struct ieee80211_tx_info *i)
{
	lx_rate_result(sta, i);
	if ((i->flags & IEEE80211_TX_STAT_ACK) && m->net != NULL)
		lxn_answered(m->net);
}

void linuxkpi_ieee80211_tx_status(struct ieee80211_hw *hw, struct sk_buff *s) { result(hw_m(hw), hw_m(hw)->sta, IEEE80211_SKB_CB(s)); kfree_skb(s); }
void linuxkpi_ieee80211_free_txskb(struct ieee80211_hw *hw, struct sk_buff *s, int why) { kfree_skb(s); }

void
linuxkpi_ieee80211_tx_status_ext(struct ieee80211_hw *hw, struct ieee80211_tx_status *st)
{
	if (st->info != NULL)
		result(hw_m(hw), st->sta, st->info);
	if (st->skb != NULL) {
		if (st->free_list != NULL)
			list_add_tail(&st->skb->list, st->free_list);
		else
			kfree_skb(st->skb);
	}
}

/* ---- from net.c: frames to send ---- */

int
lxm_room(struct lxm *m)
{
	if (m->waiting >= ROOM_FULL || (m->away && m->ops->wake_tx_queue == NULL)) {
		m->full = 1;
		return (0);
	}
	return (m->started);
}

int
lxm_buffer(struct lxm *m, size_t n, struct lx_out *o)
{
	struct sk_buff *s = alloc_skb(m->hw.extra_tx_headroom + IEEE80211_CCMP_HDR_LEN + 16 + n + 64, GFP_ATOMIC);

	if (s == NULL)
		return (ENOMEM);
	skb_reserve(s, roundup2(m->hw.extra_tx_headroom + IEEE80211_CCMP_HDR_LEN, 8));
	o->skb = s;
	o->data = skb_put(s, n);
	return (0);
}

void lxm_buffer_free(struct lx_out *o) { kfree_skb(o->skb); o->skb = NULL; }

static int
key_index(int pairwise, int id)
{
	return (pairwise ? 0 : 1 + (id & 3));
}

/* Room for what goes before the encrypted part, or that itself. */
static void
put_iv(struct sk_buff *s, struct ieee80211_key_conf *k, int mgmt)
{
	int hl = ieee80211_hdrlen(((struct ieee80211_hdr *)s->data)->frame_control);
	uint64_t pn;
	uint8_t *p;

	if (!(k->flags & (IEEE80211_KEY_FLAG_GENERATE_IV | IEEE80211_KEY_FLAG_PUT_IV_SPACE)) &&
	    !((k->flags & IEEE80211_KEY_FLAG_GENERATE_IV_MGMT) && mgmt))
		return;
	p = skb_push(s, IEEE80211_CCMP_HDR_LEN);
	memmove(p, p + IEEE80211_CCMP_HDR_LEN, hl);
	p += hl;
	memset(p, 0, IEEE80211_CCMP_HDR_LEN);
	if (k->flags & IEEE80211_KEY_FLAG_PUT_IV_SPACE)
		return;
	pn = atomic64_inc_return(&k->tx_pn);
	p[0] = pn;
	p[1] = pn >> 8;
	p[3] = 0x20 | k->keyidx << 6;
	p[4] = pn >> 16;
	p[5] = pn >> 24;
	p[6] = pn >> 32;
	p[7] = pn >> 40;
}

void
lxm_tx(struct lxm *m, struct lx_out *o, int flags, int keyid)
{
	struct sk_buff *s = o->skb;
	struct ieee80211_hdr *h = (struct ieee80211_hdr *)s->data;
	struct ieee80211_tx_info *info = IEEE80211_SKB_CB(s);
	struct ieee80211_key_conf *k = NULL;
	struct ieee80211_sta *sta = m->sta_known || m->sta_state >= IEEE80211_STA_NONE ? m->sta : NULL;
	struct ieee80211_txq *t = NULL;
	int tid = 0, mgmt = ieee80211_is_mgmt(h->frame_control), data = ieee80211_is_data_present(h->frame_control);

	o->skb = NULL;
	if (!m->started || m->vif == NULL || m->dead || m->restarting) {
		kfree_skb(s);
		return;
	}
	memset(info, 0, sizeof(*info));
	info->band = m->hw.conf.chandef.chan != NULL ? m->hw.conf.chandef.chan->band : NL80211_BAND_2GHZ;
	if (m->on_channel)
		info->band = m->home.chan->band;
	info->control.vif = m->vif;
	if (flags & LXM_TX_HWKEY) {
		k = m->keys[key_index(flags & LXM_TX_PAIRWISE, keyid)].k;
		if (k == NULL) {
			kfree_skb(s);
			return;
		}
		info->control.hw_key = k;
		put_iv(s, k, mgmt);
		h = (struct ieee80211_hdr *)s->data;
	} else
		info->flags |= IEEE80211_TX_INTFL_DONT_ENCRYPT;
	if (ieee80211_is_data_qos(h->frame_control))
		tid = *ieee80211_get_qos_ctl(h) & IEEE80211_QOS_CTL_TID_MASK;
	else if (!mgmt)
		info->flags |= IEEE80211_TX_CTL_ASSIGN_SEQ;
	info->flags |= IEEE80211_TX_CTL_FIRST_FRAGMENT;		/* (there are no others) */
	if (is_multicast_ether_addr(h->addr1))
		info->flags |= IEEE80211_TX_CTL_NO_ACK;
	if (flags & LXM_TX_EAPOL) {
		info->control.flags |= IEEE80211_TX_CTRL_PORT_CTRL_PROTO;
		s->protocol = htons(ETH_P_PAE);
	} else
		s->protocol = htons(ETH_P_802_3);
	s->priority = mgmt ? 7 : tid;
	skb_reset_mac_header(s);
	skb_set_network_header(s, ieee80211_hdrlen(h->frame_control) + (k != NULL ? s->len >= 8 ? 8 : 0 : 0));
	skb_set_transport_header(s, skb_network_offset(s));

	if (sta != NULL && data && ieee80211_is_data_qos(h->frame_control))
		t = sta->txq[tid];
	else if (sta != NULL && data)
		t = sta->txq[0];
	else if (sta != NULL && ieee80211_hw_check(&m->hw, STA_MMPDU_TXQ) && mgmt)
		t = sta->txq[IEEE80211_NUM_TIDS];
	skb_set_queue_mapping(s, t != NULL ? t->ac : IEEE80211_AC_VO);
	info->hw_queue = m->vif->hw_queue[skb_get_queue_mapping(s)];
	lx_rate_choose(&m->hw, sta, s, info);
	if (t != NULL && m->ops->wake_tx_queue != NULL) {
		struct mtxq *q = MTXQ(t);

		__skb_queue_tail(&q->q, s);
		m->waiting++;
		if (m->wants_ba && !q->ampdu && data && sta->deflink.ht_cap.ht_supported && tid < 8 &&
		    q->since++ >= 64) {
			q->since = 0;
			lxn_ba_wanted(m->net, tid);
		}
		wake(m, t);
		return;
	}
	if (blocked(m, info->hw_queue)) {
		kfree_skb(s);		/* it will be asked for again */
		return;
	}
	drv_tx(m, sta, s);
}

/* ---- frames that came ---- */

void
linuxkpi_ieee80211_rx(struct ieee80211_hw *hw, struct sk_buff *s, struct ieee80211_sta *sta, struct napi_struct *napi, struct list_head *list)
{
	struct lxm *m = hw_m(hw);
	struct ieee80211_rx_status *st = IEEE80211_SKB_RXCB(s);
	struct ieee80211_hdr *h;
	struct lx_rx r;
	uint8_t *data;
	void *b;
	int n, hl, iv = 0, notes = 0;

	/* What a listener would like to know of the frame may lie before it. */
	if (st->flag & RX_FLAG_RADIOTAP_VHT)
		notes += sizeof(struct ieee80211_radiotap_vht);
	if (st->flag & RX_FLAG_RADIOTAP_HE)
		notes += sizeof(struct ieee80211_radiotap_he);
	if (st->flag & RX_FLAG_RADIOTAP_HE_MU)
		notes += sizeof(struct ieee80211_radiotap_he_mu);
	if (st->flag & RX_FLAG_RADIOTAP_LSIG)
		notes += sizeof(struct ieee80211_radiotap_lsig);
	if (st->flag & RX_FLAG_RADIOTAP_TLV_AT_END)
		notes = skb_mac_header(s) - s->data;
	if (notes < 0 || notes > s->len || (notes > 0 && skb_pull(s, notes) == NULL))
		goto done;
	n = s->len;
	if (ieee80211_hw_check(hw, RX_INCLUDES_FCS))
		n -= FCS_LEN;
	if (m->net == NULL || !m->started || n < 16 || pskb_may_pull(s, 24) == 0 ||
	    (st->flag & (RX_FLAG_FAILED_FCS_CRC | RX_FLAG_FAILED_PLCP_CRC | RX_FLAG_NO_PSDU | RX_FLAG_ONLY_MONITOR | RX_FLAG_MMIC_ERROR | RX_FLAG_8023)))
		goto done;
	h = (struct ieee80211_hdr *)s->data;
	hl = ieee80211_hdrlen(h->frame_control);
	if (n < hl || ieee80211_is_ctl(h->frame_control))
		goto done;
	memset(&r, 0, sizeof(r));
	r.dbm = st->flag & RX_FLAG_NO_SIGNAL_VAL ? -100 : st->signal;
	r.chan = linuxkpi_ieee80211_frequency_to_channel(st->freq, 0);
	r.stamp = st->mactime;
	r.same_pn = (st->flag & RX_FLAG_ALLOW_SAME_PN) != 0;
	r.ordered = ieee80211_hw_check(hw, SUPPORTS_REORDERING_BUFFER);
	/* ath10k takes the bit "protected" away with the number: it is the flag that says so. */
	if ((st->flag & RX_FLAG_DECRYPTED) &&
	    (ieee80211_has_protected(h->frame_control) || (st->flag & RX_FLAG_IV_STRIPPED))) {
		r.decrypted = 1;
		/* (without its number it has not got its sum either) */
		if (!(st->flag & (RX_FLAG_MIC_STRIPPED | RX_FLAG_IV_STRIPPED)))
			n -= IEEE80211_CCMP_MIC_LEN;
		/* A driver with several queues has compared the number itself, for
		   each queue; here the frames of all of them come in any order. */
		else if ((st->flag & (RX_FLAG_PN_VALIDATED | RX_FLAG_IV_STRIPPED)) == RX_FLAG_PN_VALIDATED)
			iv = IEEE80211_CCMP_HDR_LEN;
		if (iv != 0 || (st->flag & RX_FLAG_IV_STRIPPED))
			h->frame_control &= ~cpu_to_le16(IEEE80211_FCTL_PROTECTED);
		n -= iv;
		if (n < hl)
			goto done;
	}
	/* The driver has looked for frames that came twice. The pieces of an A-MSDU
	   have the same number, and are none. */
	if (st->flag & RX_FLAG_DUP_VALIDATED)
		h->frame_control &= ~cpu_to_le16(IEEE80211_FCTL_RETRY);
	if (ieee80211_is_data_present(h->frame_control) && !is_multicast_ether_addr(h->addr1))
		m->last = *st;
	b = lxn_rx_buffer(n, &data);
	if (b == NULL)
		goto done;
	if (skb_copy_bits(s, 0, data, hl) != 0 || skb_copy_bits(s, hl + iv, data + hl, n - hl) != 0) {
		/* (its length is wrong) */
		r.decrypted = 0;
		memset(data, 0, n);
	}
	kfree_skb(s);
	lxn_rx(m->net, b, &r);
	return;
done:
	kfree_skb(s);
}

/*
 * The driver calls this with its own lock held, which it takes again for a
 * frame that is to be sent: what came is looked at when it has let go, or the
 * answer to the first message of WPA's handshake finds the lock taken.
 */
void
linuxkpi_ieee80211_rx_later(struct ieee80211_hw *hw, struct sk_buff *s)
{
	struct lxm *m = hw_m(hw);

	skb_queue_tail(&m->came, s);
	tasklet_schedule(&m->take);
}

static void
came_run(struct tasklet_struct *t)
{
	struct lxm *m = container_of(t, struct lxm, take);
	struct sk_buff *s;

	while ((s = skb_dequeue(&m->came)) != NULL)
		linuxkpi_ieee80211_rx(&m->hw, s, NULL, NULL, NULL);
}

/* ---- the station that is the access point ---- */

static void
sta_free(struct lxm *m, struct ieee80211_sta *sta)
{
	int i;

	for (i = 0; i < TXQS; i++)
		if (sta->txq[i] != NULL) {
			txq_empty(m, sta->txq[i]);
			kfree(MTXQ(sta->txq[i]));
		}
	kfree(MSTA(sta)->rate);
	kfree(MSTA(sta));
}

static struct ieee80211_sta *
sta_new(struct lxm *m, const struct lx_bss *b)
{
	struct msta *ms = kzalloc(sizeof(*ms) + m->hw.sta_data_size, GFP_KERNEL);
	struct ieee80211_sta *sta;
	struct mtxq *q;
	int i, n = ieee80211_hw_check(&m->hw, STA_MMPDU_TXQ) ? TXQS : TXQS - 1;

	if (ms == NULL)
		return (NULL);
	ms->m = m;
	sta = &ms->sta;
	ether_addr_copy(sta->addr, b->bssid);
	ether_addr_copy(sta->deflink.addr, b->bssid);
	sta->deflink.sta = sta;
	sta->deflink.rx_nss = 1;
	sta->deflink.smps_mode = IEEE80211_SMPS_OFF;
	sta->smps_mode = IEEE80211_SMPS_OFF;
	sta->link[0] = &sta->deflink;
	sta->max_amsdu_subframes = 0;
	for (i = 0; i < n && m->ops->wake_tx_queue != NULL; i++) {
		if ((q = kzalloc(txq_size(m), GFP_KERNEL)) == NULL) {
			/* (drivers take it for granted that all are there) */
			sta_free(m, sta);
			return (NULL);
		}
		txq_init(m, q, sta, i);
		sta->txq[i] = &q->txq;
	}
	return (sta);
}

static int
sta_to(struct lxm *m, enum ieee80211_sta_state to)
{
	enum ieee80211_sta_state from = m->sta_state;
	int e = 0;

	if (m->sta == NULL)
		return (-ENOENT);
	while (from != to && e == 0) {
		enum ieee80211_sta_state next = to > from ? from + 1 : from - 1;

		if (m->ops->sta_state != NULL)
			e = m->ops->sta_state(&m->hw, m->vif, m->sta, from, next);
		else if (from == IEEE80211_STA_AUTH && next == IEEE80211_STA_ASSOC) {
			if (m->ops->sta_add != NULL)
				e = m->ops->sta_add(&m->hw, m->vif, m->sta);
			m->sta_known = e == 0;
		} else if (from == IEEE80211_STA_ASSOC && next == IEEE80211_STA_AUTH) {
			if (m->ops->sta_remove != NULL && m->sta_known)
				m->ops->sta_remove(&m->hw, m->vif, m->sta);
			m->sta_known = 0;
		}
		if (e != 0) {
			if (next > from) {
				printf("%s: the access point goes from state %d to %d: error %d\n", dev_name(m->dev), from, next, e);
				break;
			}
			e = 0;		/* the way back always goes on */
		}
		from = next;
		m->sta_state = from;
		if (m->ops->sta_state != NULL)
			m->sta_known = from >= IEEE80211_STA_NONE;
	}
	return (e);
}

static u32
rates_of(struct lxm *m, const struct lx_bss *b, int basic)
{
	struct ieee80211_supported_band *band = m->wiphy.bands[m->home.chan->band];
	u32 r = 0;
	int i, k;

	for (i = 0; i < b->nrates; i++)
		for (k = 0; k < band->n_bitrates; k++)
			if (band->bitrates[k].bitrate == (b->rates[i] & 0x7f) * 5 && (!basic || (b->rates[i] & 0x80)))
				r |= BIT(k);
	if (r == 0)
		r = basic ? 1 : BIT(band->n_bitrates) - 1;
	return (r);
}

static int
streams(uint16_t map)
{
	int i;

	for (i = 7; i >= 0; i--)
		if (((map >> (2 * i)) & 3) != 3)
			return (i + 1);
	return (1);
}

/* The streams and rates that both have. */
static uint16_t
both(uint16_t a, uint16_t b)
{
	uint16_t r = 0;
	int i, x, y;

	for (i = 0; i < 8; i++) {
		x = (a >> (2 * i)) & 3;
		y = (b >> (2 * i)) & 3;
		r |= (x == 3 || y == 3 ? 3 : min(x, y)) << (2 * i);
	}
	return (r);
}

static void
sta_caps(struct lxm *m, const struct lx_bss *b)
{
	struct ieee80211_supported_band *band = m->wiphy.bands[m->home.chan->band];
	struct ieee80211_link_sta *l = &m->sta->deflink;
	const struct ieee80211_sta_he_cap *he = ieee80211_get_he_iftype_cap(band, NL80211_IFTYPE_STATION);
	int i, n;

	l->supp_rates[band->band] = rates_of(m, b, 0);
	m->sta->wme = b->qos;
	m->sta->mfp = b->mfp;
	m->sta->aid = b->aid;
	l->rx_nss = 1;
	l->bandwidth = IEEE80211_STA_RX_BW_20;
	memset(&l->ht_cap, 0, sizeof(l->ht_cap));
	memset(&l->vht_cap, 0, sizeof(l->vht_cap));
	memset(&l->he_cap, 0, sizeof(l->he_cap));
	if (b->ht != 0 && band->ht_cap.ht_supported && b->qos) {
		uint16_t ours = band->ht_cap.cap, cap = b->ht;

		l->ht_cap.ht_supported = true;
		/* what it can receive, of what we can send */
		cap &= ours | ~(IEEE80211_HT_CAP_LDPC_CODING | IEEE80211_HT_CAP_SUP_WIDTH_20_40 |
		    IEEE80211_HT_CAP_GRN_FLD | IEEE80211_HT_CAP_SGI_20 | IEEE80211_HT_CAP_SGI_40 | IEEE80211_HT_CAP_DSSSCCK40);
		if (!(ours & IEEE80211_HT_CAP_TX_STBC))
			cap &= ~IEEE80211_HT_CAP_RX_STBC;
		if (!(ours & IEEE80211_HT_CAP_RX_STBC))
			cap &= ~IEEE80211_HT_CAP_TX_STBC;
		l->ht_cap.cap = cap;
		l->ht_cap.ampdu_factor = b->ht_ampdu & 3;
		l->ht_cap.ampdu_density = (b->ht_ampdu >> 2) & 7;
		l->ht_cap.mcs.tx_params = b->ht_tx;
		for (i = 0; i < 4; i++)
			l->ht_cap.mcs.rx_mask[i] = b->ht_mcs[i] & band->ht_cap.mcs.rx_mask[i];
		if (b->ht_mcs[4] & band->ht_cap.mcs.rx_mask[4] & 1)
			l->ht_cap.mcs.rx_mask[4] |= 1;
		for (n = 1, i = 0; i < 4; i++)
			if (l->ht_cap.mcs.rx_mask[i] != 0)
				n = i + 1;
		l->rx_nss = n;
		if (cap & IEEE80211_HT_CAP_SUP_WIDTH_20_40)
			l->bandwidth = IEEE80211_STA_RX_BW_40;
		l->agg.max_amsdu_len = cap & IEEE80211_HT_CAP_MAX_AMSDU ? IEEE80211_MAX_MPDU_LEN_HT_7935 : IEEE80211_MAX_MPDU_LEN_HT_3839;
	}
	if (l->ht_cap.ht_supported && b->has_vht && band->vht_cap.vht_supported) {
		uint32_t ours = band->vht_cap.cap, cap = b->vht;

		l->vht_cap.vht_supported = true;
		cap &= ours | ~(IEEE80211_VHT_CAP_RXLDPC | IEEE80211_VHT_CAP_SHORT_GI_80 | IEEE80211_VHT_CAP_SHORT_GI_160);
		if (!(ours & IEEE80211_VHT_CAP_TXSTBC))
			cap &= ~IEEE80211_VHT_CAP_RXSTBC_MASK;
		if (!(ours & IEEE80211_VHT_CAP_RXSTBC_MASK))
			cap &= ~IEEE80211_VHT_CAP_TXSTBC;
		/* beamforming needs both ends */
		if (!(ours & IEEE80211_VHT_CAP_SU_BEAMFORMER_CAPABLE))
			cap &= ~IEEE80211_VHT_CAP_SU_BEAMFORMEE_CAPABLE;
		if (!(ours & IEEE80211_VHT_CAP_SU_BEAMFORMEE_CAPABLE))
			cap &= ~(IEEE80211_VHT_CAP_SU_BEAMFORMER_CAPABLE | IEEE80211_VHT_CAP_MU_BEAMFORMER_CAPABLE);
		l->vht_cap.cap = cap;
		l->vht_cap.vht_mcs.rx_mcs_map = cpu_to_le16(both(b->vht_rx, le16_to_cpu(band->vht_cap.vht_mcs.tx_mcs_map)));
		l->vht_cap.vht_mcs.tx_mcs_map = cpu_to_le16(both(b->vht_tx, le16_to_cpu(band->vht_cap.vht_mcs.rx_mcs_map)));
		l->rx_nss = streams(le16_to_cpu(l->vht_cap.vht_mcs.rx_mcs_map));
		if (b->width >= 80)
			l->bandwidth = b->width >= 160 ? IEEE80211_STA_RX_BW_160 : IEEE80211_STA_RX_BW_80;
		switch (cap & IEEE80211_VHT_CAP_MAX_MPDU_MASK) {
		case IEEE80211_VHT_CAP_MAX_MPDU_LENGTH_11454: l->agg.max_amsdu_len = IEEE80211_MAX_MPDU_LEN_VHT_11454; break;
		case IEEE80211_VHT_CAP_MAX_MPDU_LENGTH_7991: l->agg.max_amsdu_len = IEEE80211_MAX_MPDU_LEN_VHT_7991; break;
		default: l->agg.max_amsdu_len = IEEE80211_MAX_MPDU_LEN_VHT_3895; break;
		}
	}
	if (b->has_he && he != NULL && he->has_he) {
		l->he_cap.has_he = true;
		memcpy(l->he_cap.he_cap_elem.mac_cap_info, b->he_mac, sizeof(b->he_mac));
		memcpy(l->he_cap.he_cap_elem.phy_cap_info, b->he_phy, sizeof(b->he_phy));
		if (b->he_phy[6] & IEEE80211_HE_PHY_CAP6_PPE_THRESHOLD_PRESENT) {
			/* what they are is not kept by net80211: the longest padding is always right */
			l->he_cap.he_cap_elem.phy_cap_info[6] &= ~IEEE80211_HE_PHY_CAP6_PPE_THRESHOLD_PRESENT;
			l->he_cap.he_cap_elem.phy_cap_info[9] &= ~IEEE80211_HE_PHY_CAP9_NOMINAL_PKT_PADDING_MASK;
			l->he_cap.he_cap_elem.phy_cap_info[9] |= IEEE80211_HE_PHY_CAP9_NOMINAL_PKT_PADDING_16US <<
			    IEEE80211_HE_PHY_CAP9_NOMINAL_PKT_PADDING_POS;
		}
		l->he_cap.he_mcs_nss_supp.rx_mcs_80 = cpu_to_le16(both(b->he_rx80, le16_to_cpu(he->he_mcs_nss_supp.tx_mcs_80)));
		l->he_cap.he_mcs_nss_supp.tx_mcs_80 = cpu_to_le16(both(b->he_tx80, le16_to_cpu(he->he_mcs_nss_supp.rx_mcs_80)));
		l->he_cap.he_mcs_nss_supp.rx_mcs_160 = cpu_to_le16(both(b->he_rx160, le16_to_cpu(he->he_mcs_nss_supp.tx_mcs_160)));
		l->he_cap.he_mcs_nss_supp.tx_mcs_160 = cpu_to_le16(both(b->he_tx160, le16_to_cpu(he->he_mcs_nss_supp.rx_mcs_160)));
		l->he_cap.he_mcs_nss_supp.rx_mcs_80p80 = l->he_cap.he_mcs_nss_supp.tx_mcs_80p80 = cpu_to_le16(0xffff);
		l->rx_nss = max_t(int, l->rx_nss, streams(le16_to_cpu(l->he_cap.he_mcs_nss_supp.rx_mcs_80)));
	}
	if (b->width < 40)
		l->bandwidth = IEEE80211_STA_RX_BW_20;
	else if (b->width == 40)
		l->bandwidth = IEEE80211_STA_RX_BW_40;
	/* (A-MSDUs are not made here) */
	l->agg.max_rc_amsdu_len = l->agg.max_amsdu_len;
}

/* ---- joining and leaving ---- */

static void
conf_common(struct lxm *m, const struct lx_bss *b)
{
	struct ieee80211_bss_conf *c = &m->vif->bss_conf;

	c->use_cts_prot = b->protect;
	c->use_short_slot = b->short_slot || m->home.chan->band == NL80211_BAND_5GHZ;
	c->use_short_preamble = b->short_preamble;
	c->ht_operation_mode = b->ht_mode;
	c->qos = b->qos;
	m->bss = *b;
}

/*
 * The driver keeps the card on the channel until the answer is here. The
 * number of the link is 0 for a connection that has only one.
 */
static void
prepare(struct lxm *m, int kind)
{
	struct ieee80211_prep_tx_info p;

	m->prepared = kind;
	if (m->ops->mgd_prepare_tx == NULL)
		return;
	memset(&p, 0, sizeof(p));
	p.subtype = kind;
	m->ops->mgd_prepare_tx(&m->hw, m->vif, &p);
}

static void
answered(struct lxm *m, int success)
{
	struct ieee80211_prep_tx_info p;

	if (m->prepared < 0)
		return;
	memset(&p, 0, sizeof(p));
	p.subtype = m->prepared;
	p.success = success;
	m->prepared = -1;
	if (m->ops->mgd_complete_tx != NULL)
		m->ops->mgd_complete_tx(&m->hw, m->vif, &p);
}

int
lxm_join(struct lxm *m, const struct lx_bss *b)
{
	struct ieee80211_vif *v = m->vif;
	struct ieee80211_bss_conf *c;
	int e;

	if (!m->started || v == NULL)
		return (ENXIO);
	if (m->sta != NULL)
		lxm_leave(m);
	LOCK(m);
	e = channel_on(m, b);
	if (e != 0)
		goto out;
	c = &v->bss_conf;
	ether_addr_copy(v->cfg.ap_addr, b->bssid);
	c->bssid = v->cfg.ap_addr;
	v->cfg.ssid_len = min_t(int, b->ssid_len, sizeof(v->cfg.ssid));
	memcpy(v->cfg.ssid, b->ssid, v->cfg.ssid_len);
	c->basic_rates = rates_of(m, b, 1);
	c->beacon_int = b->interval != 0 ? b->interval : 100;
	c->dtim_period = max_t(int, b->dtim, 1);
	memcpy(&c->sync_tsf, b->tsf, sizeof(c->sync_tsf));
	c->txpower = m->home.chan->max_power;
	conf_common(m, b);
	if ((m->sta = sta_new(m, b)) == NULL) {
		e = -ENOMEM;
		goto out;
	}
	m->sta_state = IEEE80211_STA_NOTEXIST;
	m->sta->deflink.supp_rates[m->home.chan->band] = c->basic_rates;
	changed(m, BSS_CHANGED_BSSID | BSS_CHANGED_BASIC_RATES | BSS_CHANGED_BEACON_INT | BSS_CHANGED_TXPOWER);
	e = sta_to(m, IEEE80211_STA_NONE);
	if (e == 0)
		prepare(m, IEEE80211_STYPE_AUTH);
out:
	UNLOCK(m);
	if (e != 0)
		lxm_leave(m);
	return (e < 0 ? -e : e);
}

int
lxm_assoc(struct lxm *m, const struct lx_bss *b)
{
	struct ieee80211_vif *v = m->vif;
	struct ieee80211_bss_conf *c;
	struct cfg80211_chan_def d;
	struct ieee80211_prep_tx_info p;
	u64 what = 0;
	u32 basic;
	int e;

	if (m->sta == NULL || v == NULL)
		return (ENXIO);
	LOCK(m);
	c = &v->bss_conf;
	/* the answer may say another width than the beacon did */
	if (chandef_of(m, &d, b->freq, width_of(b), b->center) == 0 &&
	    (d.width != m->home.width || d.center_freq1 != m->home.center_freq1)) {
		m->home = m->ctx->def = m->ctx->min_def = m->ctx->ap = c->chanreq.oper = d;
		if (m->ops->change_chanctx != NULL)
			m->ops->change_chanctx(&m->hw, m->ctx, IEEE80211_CHANCTX_CHANGE_WIDTH);
		changed(m, BSS_CHANGED_BANDWIDTH);
	}
	conf_common(m, b);
	/* (told before the authentication; only once more if they are others: brcmsmac has forgotten its rates by now) */
	if ((basic = rates_of(m, b, 1)) != c->basic_rates) {
		c->basic_rates = basic;
		what = BSS_CHANGED_BASIC_RATES;
	}
	c->ht_ldpc = (b->ht & IEEE80211_HT_CAP_LDPC_CODING) != 0;
	c->vht_ldpc = b->has_vht && (b->vht & IEEE80211_VHT_CAP_RXLDPC) != 0;
	c->he_support = b->has_he;
	c->he_ldpc = b->has_he;
	c->assoc_capability = b->capinfo;
	if (b->has_he) {
		u32 p = b->he_oper[0] | b->he_oper[1] << 8 | b->he_oper[2] << 16 | (u32)b->he_oper[3] << 24;

		c->he_oper.params = p;
		c->he_bss_color.color = (p >> 24) & 0x3f;
		c->he_bss_color.enabled = !(p >> 31);
		c->htc_trig_based_pkt_ext = p & 7;
		c->frame_time_rts_th = (p >> 4) & 0x3ff;
	}
	sta_caps(m, b);
	e = sta_to(m, IEEE80211_STA_AUTH);
	if (e == 0)
		e = sta_to(m, IEEE80211_STA_ASSOC);
	if (e != 0) {
		UNLOCK(m);
		return (e < 0 ? -e : e);
	}
	if (!ieee80211_hw_check(&m->hw, HAS_RATE_CONTROL)) {
		kfree(MSTA(m->sta)->rate);
		MSTA(m->sta)->rate = lx_rate_new(&m->hw, m->sta, m->home.chan->band);
	}
	set_queues(m, b->qos ? b->ac : NULL);
	v->cfg.assoc = true;
	v->cfg.aid = b->aid;
	what |= BSS_CHANGED_ASSOC | BSS_CHANGED_QOS | BSS_CHANGED_BSSID | BSS_CHANGED_ERP_CTS_PROT |
	    BSS_CHANGED_ERP_PREAMBLE | BSS_CHANGED_ERP_SLOT | BSS_CHANGED_HT | BSS_CHANGED_BEACON_INFO | BSS_CHANGED_PS | BSS_CHANGED_SSID;
	if (b->has_he)
		what |= BSS_CHANGED_HE_BSS_COLOR | BSS_CHANGED_HE_OBSS_PD;
	changed(m, what);
	answered(m, 1);
	UNLOCK(m);
	return (0);
}

/* Before each frame that asks to be let in: the first of them is told by lxm_join(). */
void
lxm_prepare(struct lxm *m, int assoc)
{
	LOCK(m);
	if (m->started && m->sta != NULL && m->sta_state < IEEE80211_STA_ASSOC) {
		if (assoc && m->prepared == IEEE80211_STYPE_AUTH)
			answered(m, 1);
		prepare(m, assoc ? IEEE80211_STYPE_ASSOC_REQ : IEEE80211_STYPE_AUTH);
	}
	UNLOCK(m);
}

void
lxm_authorized(struct lxm *m)
{
	LOCK(m);
	if (m->sta != NULL && m->sta_state == IEEE80211_STA_ASSOC)
		sta_to(m, IEEE80211_STA_AUTHORIZED);
	UNLOCK(m);
}

void
lxm_update(struct lxm *m, const struct lx_bss *b)
{
	struct lx_bss was = m->bss;
	u64 what = 0;

	if (m->sta == NULL || m->vif == NULL || !m->vif->cfg.assoc)
		return;
	LOCK(m);
	conf_common(m, b);
	if (was.protect != b->protect) what |= BSS_CHANGED_ERP_CTS_PROT;
	if (was.short_slot != b->short_slot) what |= BSS_CHANGED_ERP_SLOT;
	if (was.short_preamble != b->short_preamble) what |= BSS_CHANGED_ERP_PREAMBLE;
	if (was.ht_mode != b->ht_mode) what |= BSS_CHANGED_HT;
	changed(m, what);
	if (b->qos && memcmp(was.ac, b->ac, sizeof(was.ac)) != 0)
		set_queues(m, b->ac);
	UNLOCK(m);
}

/* What waits and was meant for a key that goes: it has its number, and points to it. */
static void
txq_drop_key(struct lxm *m, struct ieee80211_txq *t, const struct ieee80211_key_conf *k)
{
	struct sk_buff *s, *n;
	struct mtxq *q;

	if (t == NULL)
		return;
	q = MTXQ(t);
	skb_queue_walk_safe(&q->q, s, n)
		if (IEEE80211_SKB_CB(s)->control.hw_key == k) {
			__skb_unlink(s, &q->q);
			m->waiting--;
			kfree_skb(s);
		}
}

static void
key_off(struct lxm *m, int i, int tell)
{
	struct ieee80211_key_conf *k = m->keys[i].k;
	int t;

	if (k == NULL)
		return;
	m->keys[i].k = NULL;
	if (m->sta != NULL)
		for (t = 0; t < TXQS; t++)
			txq_drop_key(m, m->sta->txq[t], k);
	if (m->vif != NULL)
		txq_drop_key(m, m->vif->txq, k);
	room_again(m);
	if (tell)
		m->ops->set_key(&m->hw, DISABLE_KEY, m->vif, i == 0 ? m->sta : NULL, k);
	synchronize_rcu();
	explicit_bzero(k, sizeof(*k) + k->keylen);
	kfree(k);
}

/* `tell' 0: the driver has forgotten everything already. */
/* The driver and the card hold something for each agreement: it ends before the station goes. */
static void
rx_blocks_off(struct lxm *m)
{
	struct ieee80211_ampdu_params a;
	int i;

	for (i = 0; i < IEEE80211_NUM_TIDS; i++) {
		if (!(m->rx_blocks & (1 << i)) || m->sta == NULL)
			continue;
		memset(&a, 0, sizeof(a));
		a.sta = m->sta;
		a.tid = i;
		a.action = IEEE80211_AMPDU_RX_STOP;
		m->ops->ampdu_action(&m->hw, m->vif, &a);
	}
	m->rx_blocks = 0;
}

static void
leave(struct lxm *m, int tell)
{
	struct ieee80211_vif *v = m->vif;
	struct ieee80211_sta *sta = m->sta;
	struct ieee80211_bss_conf *c;
	struct ieee80211_ampdu_params a;
	int i;

	if (v == NULL)
		return;
	if (tell)
		answered(m, 0);
	m->prepared = -1;
	c = &v->bss_conf;
	if (tell)
		rx_blocks_off(m);
	m->rx_blocks = 0;
	if (sta != NULL) {
		for (i = 0; i < TXQS; i++) {
			struct mtxq *q = sta->txq[i] != NULL ? MTXQ(sta->txq[i]) : NULL;

			txq_empty(m, sta->txq[i]);
			if (q == NULL || !q->ampdu)
				continue;
			q->ampdu = q->held = 0;
			if (tell && m->ops->ampdu_action != NULL) {
				memset(&a, 0, sizeof(a));
				a.sta = sta;
				a.tid = i;
				a.action = IEEE80211_AMPDU_TX_STOP_FLUSH_CONT;
				m->ops->ampdu_action(&m->hw, v, &a);
			}
		}
		if (tell && m->ops->flush != NULL)
			m->ops->flush(&m->hw, v, BIT(IEEE80211_NUM_ACS) - 1, true);
		if (tell && m->sta_state == IEEE80211_STA_AUTHORIZED)
			sta_to(m, IEEE80211_STA_ASSOC);
	}
	for (i = 0; i < NKEYS; i++)
		key_off(m, i, tell);
	if (sta != NULL) {
		if (tell && m->ops->sta_pre_rcu_remove != NULL)
			m->ops->sta_pre_rcu_remove(&m->hw, v, sta);
		if (tell)
			sta_to(m, IEEE80211_STA_NOTEXIST);
		m->sta = NULL;
		m->sta_known = 0;
		m->sta_state = IEEE80211_STA_NOTEXIST;
	}
	if (m->ctx != NULL) {
		u64 what = BSS_CHANGED_BSSID | BSS_CHANGED_HT;

		if (v->cfg.assoc)
			what |= BSS_CHANGED_ASSOC;
		v->cfg.assoc = false;
		v->cfg.aid = 0;
		memset(v->cfg.ap_addr, 0, ETH_ALEN);
		c->ht_operation_mode = 0;
		c->use_cts_prot = false;
		c->use_short_slot = false;
		c->use_short_preamble = false;
		c->qos = false;
		c->dtim_period = 0;
		c->beacon_int = 0;
		c->he_support = false;
		if (tell)
			changed(m, what);
		channel_off(m, tell);
	}
	if (sta != NULL) {
		synchronize_rcu();
		sta_free(m, sta);
	}
	room_again(m);
}

void
lxm_leave(struct lxm *m)
{
	LOCK(m);
	leave(m, 1);
	UNLOCK(m);
}

/* ---- keys ---- */

int
lxm_key(struct lxm *m, int pairwise, int id, const uint8_t *key, int len, uint64_t tsc, const uint64_t *rsc)
{
	struct ieee80211_key_conf *k;
	int i = key_index(pairwise, id), t, e;

	if (m->sta == NULL || m->ops->set_key == NULL || freetnu_option("wlannohwkey"))
		return (EOPNOTSUPP);
	LOCK(m);
	key_off(m, i, 1);
	k = kzalloc(sizeof(*k) + len, GFP_KERNEL);
	if (k == NULL) {
		UNLOCK(m);
		return (ENOMEM);
	}
	k->cipher = WLAN_CIPHER_SUITE_CCMP;
	k->icv_len = IEEE80211_CCMP_MIC_LEN;
	k->iv_len = IEEE80211_CCMP_HDR_LEN;
	k->keyidx = id;
	k->keylen = len;
	k->link_id = pairwise ? -1 : 0;		/* (that of the only link: as Linux numbers them) */
	k->flags = pairwise ? IEEE80211_KEY_FLAG_PAIRWISE : 0;
	if (pairwise && m->sta->mfp)
		k->flags |= IEEE80211_KEY_FLAG_RX_MGMT;
	memcpy(k->key, key, len);
	atomic64_set(&k->tx_pn, tsc);
	for (t = 0; t <= IEEE80211_NUM_TIDS; t++)
		m->keys[i].rsc[t] = rsc != NULL ? rsc[t < IEEE80211_NUM_TIDS ? t : 0] : 0;
	k->_rsc = m->keys[i].rsc;
	e = m->ops->set_key(&m->hw, SET_KEY, m->vif, pairwise ? m->sta : NULL, k);
	if (e != 0) {
		explicit_bzero(k, sizeof(*k) + len);
		kfree(k);
	} else
		m->keys[i].k = k;
	UNLOCK(m);
	return (e < 0 ? -e : e > 0 ? EOPNOTSUPP : 0);
}

void
lxm_key_gone(struct lxm *m, int pairwise, int id)
{
	LOCK(m);
	if (m->sta != NULL)
		key_off(m, key_index(pairwise, id), 1);
	UNLOCK(m);
}

int
lxm_has_key(struct lxm *m, int pairwise, int id)
{
	struct ieee80211_key_conf *k = m->keys[key_index(pairwise, id)].k;

	return (k != NULL && k->keyidx == id);
}

uint64_t
lxm_pn(struct lxm *m, int pairwise, int id, uint64_t pn)
{
	struct ieee80211_key_conf *k = m->keys[key_index(pairwise, id)].k;

	if (k == NULL)
		return (pn);
	if ((uint64_t)atomic64_read(&k->tx_pn) < pn)
		atomic64_set(&k->tx_pn, pn);
	return (atomic64_read(&k->tx_pn));
}

/* ---- agreements for A-MPDUs ---- */

int
lxm_ba_tx(struct lxm *m, int tid, int step, uint16_t *ssn, int window)
{
	struct ieee80211_ampdu_params a;
	struct ieee80211_hdr *h;
	struct sk_buff *s;
	struct mtxq *q;
	int e;

	if (m->sta == NULL || m->sta->txq[tid] == NULL || m->ops->ampdu_action == NULL)
		return (ENXIO);
	q = MTXQ(m->sta->txq[tid]);
	memset(&a, 0, sizeof(a));
	a.sta = m->sta;
	a.tid = tid;
	LOCK(m);
	switch (step) {
	case LXM_BA_START:
		/*
		 * The first number is that of the first QoS frame that waits.
		 * They wait until there is an answer, or the access point
		 * would look for those that it has got already.
		 */
		q->held = 1;
		a.action = IEEE80211_AMPDU_TX_START;
		a.ssn = *ssn;
		skb_queue_walk(&q->q, s) {
			h = (struct ieee80211_hdr *)s->data;
			if (!ieee80211_is_data_qos(h->frame_control))
				continue;	/* (its number is of another row) */
			a.ssn = le16_to_cpu(h->seq_ctrl) >> 4;
			break;
		}
		break;
	case LXM_BA_RUN:
		a.action = IEEE80211_AMPDU_TX_OPERATIONAL;
		a.buf_size = min_t(int, window, m->hw.max_tx_aggregation_subframes);
		break;
	default:
		q->ampdu = 0;
		a.action = IEEE80211_AMPDU_TX_STOP_CONT;
		break;
	}
	e = m->ops->ampdu_action(&m->hw, m->vif, &a);
	if (step == LXM_BA_START) {
		*ssn = a.ssn;
		if (e == IEEE80211_AMPDU_TX_START_IMMEDIATE || e == IEEE80211_AMPDU_TX_START_DELAY_ADDBA)
			e = 0;
	}
	if (step == LXM_BA_RUN && e == 0)
		q->ampdu = 1;
	if (step != LXM_BA_START && m->sta != NULL) {
		q->held = 0;
		wake(m, &q->txq);
	}
	UNLOCK(m);
	return (e < 0 ? -e : e);
}

int
lxm_ba_rx(struct lxm *m, int tid, int on, uint16_t ssn, int *window)
{
	struct ieee80211_ampdu_params a;
	int e;

	if (m->sta == NULL || m->ops->ampdu_action == NULL || !ieee80211_hw_check(&m->hw, AMPDU_AGGREGATION))
		return (EOPNOTSUPP);
	memset(&a, 0, sizeof(a));
	a.sta = m->sta;
	a.tid = tid;
	a.action = on ? IEEE80211_AMPDU_RX_START : IEEE80211_AMPDU_RX_STOP;
	a.ssn = ssn;
	if (on) {
		if (*window == 0 || *window > m->hw.max_rx_aggregation_subframes)
			*window = m->hw.max_rx_aggregation_subframes;
		a.buf_size = *window;
	}
	LOCK(m);
	if (on || (m->rx_blocks & (1 << tid)))
		e = m->ops->ampdu_action(&m->hw, m->vif, &a);
	else
		e = 0;
	if (e == 0 && on)
		m->rx_blocks |= 1 << tid;
	else
		m->rx_blocks &= ~(1 << tid);
	UNLOCK(m);
	return (e < 0 ? -e : e);
}

int
linuxkpi_ieee80211_start_tx_ba_session(struct ieee80211_sta *sta, uint8_t tid, int timeout)
{
	struct lxm *m;

	if (tid >= 8 || sta->txq[tid] == NULL)
		return (-EINVAL);
	m = MSTA(sta)->m;
	if (m->net == NULL || !m->vif->cfg.assoc)
		return (-EINVAL);
	if (MTXQ(sta->txq[tid])->ampdu)
		return (-EAGAIN);
	lxn_ba_wanted(m->net, tid);
	return (0);
}

void linuxkpi_ieee80211_stop_tx_ba(struct ieee80211_sta *sta, uint8_t tid) { if (MSTA(sta)->m->net != NULL) lxn_ba_unwanted(MSTA(sta)->m->net, tid); }

/* ---- looking for access points ---- */

#define SCAN_NONE	0
#define SCAN_CARD	1		/* it does so by itself */
#define SCAN_HERE	2		/* one channel after the other */

static void send_own(struct lxm *, struct sk_buff *, int, int);

static int band_ix(struct ieee80211_channel *c) { return (c->band == NL80211_BAND_2GHZ ? LX_BAND2 : LX_BAND5); }

static void
scan_free(struct lxm *m)
{
	kfree(m->scan);
	m->scan = NULL;
	kfree(m->scan_ies);
	m->scan_ies = NULL;
}

/*
 * The next part for a card that scans by itself: a band, or everything.
 * -ENOENT: there is no more.
 */
static int
scan_card(struct lxm *m)
{
	struct ieee80211_scan_request *r = m->scan;
	struct ieee80211_channel *c;
	int all = ieee80211_hw_check(&m->hw, SINGLE_SCAN_ON_ALL_BANDS), band = -1, i, e;
	uint8_t *p;

	r->req.n_channels = 0;
	while (m->scan_next < m->scan_nfreq) {
		c = linuxkpi_ieee80211_get_channel(&m->wiphy, m->scan_freq[m->scan_next]);
		if (c != NULL && !(c->flags & IEEE80211_CHAN_DISABLED)) {
			if (!all && band != -1 && band != (int)c->band)
				break;
			band = c->band;
			r->req.channels[r->req.n_channels++] = c;
		}
		m->scan_next++;
	}
	if (r->req.n_channels == 0)
		return (-ENOENT);
	r->req.wiphy = &m->wiphy;
	r->req.wdev = &MVIF(m->vif)->wdev;
	r->req.ssids = m->scan_ssid;
	r->req.n_ssids = m->scan_nssid;
	eth_broadcast_addr(r->req.bssid);
	ether_addr_copy(r->req.mac_addr, m->vif->addr);
	memset(r->req.mac_addr_mask, 0xff, ETH_ALEN);
	r->req.scan_start = jiffies;
	r->req.ie = p = m->scan_ies;
	r->req.ie_len = 0;
	memset(&r->ies, 0, sizeof(r->ies));
	for (i = 0; i < 2; i++) {
		int b = i == LX_BAND2 ? NL80211_BAND_2GHZ : NL80211_BAND_5GHZ;

		if (all || band == b) {
			if (m->wiphy.bands[b] != NULL)
				r->req.rates[b] = BIT(m->wiphy.bands[b]->n_bitrates) - 1;
			r->ies.ies[b] = p;
			r->ies.len[b] = m->scan_ies_len[i];
			r->req.ie_len += m->scan_ies_len[i];
			if (r->req.ie_len == m->scan_ies_len[i])
				r->req.ie = p;
		}
		p += m->scan_ies_len[i];
	}
	r->ies.common_ies = p;
	e = m->ops->hw_scan(&m->hw, m->vif, r);
	return (e);
}

static void
scan_probe(struct lxm *m, struct ieee80211_channel *c)
{
	struct ieee80211_tx_info *info;
	struct sk_buff *s;
	int i, b = band_ix(c), n = m->scan_ies_len[b];

	for (i = 0; i < m->scan_nssid; i++) {
		s = linuxkpi_ieee80211_probereq_get(&m->hw, m->vif->addr, m->scan_ssid[i].ssid, m->scan_ssid[i].ssid_len, n);
		if (s == NULL)
			return;
		skb_put_data(s, m->scan_ies + (b == LX_BAND5 ? m->scan_ies_len[0] : 0), n);
		info = IEEE80211_SKB_CB(s);
		memset(info, 0, sizeof(*info));
		info->band = c->band;
		info->control.vif = m->vif;
		info->flags = IEEE80211_TX_CTL_NO_ACK | IEEE80211_TX_INTFL_DONT_ENCRYPT | IEEE80211_TX_CTL_NO_CCK_RATE;
		s->priority = 7;
		skb_set_queue_mapping(s, IEEE80211_AC_VO);
		info->hw_queue = m->vif->hw_queue[IEEE80211_AC_VO];
		lx_rate_choose(&m->hw, NULL, s, info);
		drv_tx(m, NULL, s);
	}
}

static void
flush(struct lxm *m)
{
	int i, j, left = 1;

	for (i = 0; i < 20 && left && m->sta != NULL && !m->dead; i++) {
		for (j = left = 0; j < TXQS; j++)
			if (m->sta->txq[j] != NULL)
				left += skb_queue_len(&MTXQ(m->sta->txq[j])->q);
		if (left) {
			UNLOCK(m);
			tsleep_nsec(&m->waiting, 0, "wlflush", MSEC_TO_NSEC(10));
			LOCK(m);
		}
	}
	if (m->started && !m->dead && m->vif != NULL && m->ops->flush != NULL)
		m->ops->flush(&m->hw, m->vif, BIT(IEEE80211_NUM_ACS) - 1, false);
}

void
lxm_flush(struct lxm *m)
{
	if (!m->started || m->vif == NULL)
		return;
	LOCK(m);
	flush(m);
	UNLOCK(m);
}

int lxm_scans(struct lxm *m) { return (m->ops->hw_scan != NULL && !m->scans_here); }

/*
 * A look at other channels while there is a connection: the access point is
 * told that we sleep, and keeps what it has for us until we are back.
 */
static void
scan_away(struct lxm *m, int away)
{
	struct ieee80211_hdr *h;
	struct sk_buff *s;

	if (m->away == away || (away && (!m->vif->cfg.assoc || !m->on_channel)))
		return;
	if (!away) {
		m->hw.conf.flags &= ~IEEE80211_CONF_OFFCHANNEL;
		conf_channel(m, &m->home);
		hw_config(m, IEEE80211_CONF_CHANGE_CHANNEL);
		m->away = 0;
	}
	s = m->vif->cfg.assoc ? linuxkpi_ieee80211_nullfunc_get(&m->hw, m->vif, -1, false) : NULL;
	if (s != NULL) {
		h = (struct ieee80211_hdr *)s->data;
		if (away)
			h->frame_control |= cpu_to_le16(IEEE80211_FCTL_PM);
		send_own(m, s, 7, IEEE80211_AC_VO);
	}
	if (away) {
		m->away = 1;
		if (m->ops->flush != NULL)
			m->ops->flush(&m->hw, m->vif, BIT(IEEE80211_NUM_ACS) - 1, false);
		else {
			UNLOCK(m);
			tsleep_nsec(&m->waiting, 0, "wlaway", MSEC_TO_NSEC(5));
			LOCK(m);
		}
		m->hw.conf.flags |= IEEE80211_CONF_OFFCHANNEL;
	} else {
		schedule_work(&m->run_queues);
	}
}

static void
scan_end(struct lxm *m)
{
	int tell = !m->scan_stop;

	if (m->scanning == SCAN_NONE)
		return;
	if (m->scanning == SCAN_HERE) {
		if (m->away)
			scan_away(m, 0);
		m->hw.conf.flags &= ~IEEE80211_CONF_OFFCHANNEL;
		set_filter(m, m->filter & ~FIF_BCN_PRBRESP_PROMISC);
		if (m->on_channel) {
			conf_channel(m, &m->home);
			hw_config(m, IEEE80211_CONF_CHANGE_CHANNEL);
		}
		if (m->ops->sw_scan_complete != NULL)
			m->ops->sw_scan_complete(&m->hw, m->vif);
	}
	scan_free(m);
	m->scanning = SCAN_NONE;
	wakeup(&m->scanning);
	if (tell && m->net != NULL)
		lxn_scan_done(m->net);
}

static void
scan_run(struct work_struct *w)
{
	struct lxm *m = container_of(w, struct lxm, scan_work);
	struct cfg80211_chan_def d;
	struct ieee80211_channel *c;
	int e, ms, gone = 0;

	LOCK(m);
	if (m->scanning == SCAN_CARD) {
		/* a part has been finished */
		if (m->scan_stop || (e = scan_card(m)) != 0)
			scan_end(m);
		UNLOCK(m);
		return;
	}
	while (m->scanning == SCAN_HERE && !m->scan_stop && m->scan_next < m->scan_nfreq) {
		c = linuxkpi_ieee80211_get_channel(&m->wiphy, m->scan_freq[m->scan_next++]);
		if (c == NULL || (c->flags & IEEE80211_CHAN_DISABLED) || chandef_of(m, &d, c->center_freq, 0, 0) != 0)
			continue;
		scan_away(m, 1);
		if (m->scanning != SCAN_HERE || m->scan_stop)
			break;
		conf_channel(m, &d);
		if (hw_config(m, IEEE80211_CONF_CHANGE_CHANNEL) != 0)
			continue;
		ms = SCAN_PASSIVE;
		if (!(c->flags & (IEEE80211_CHAN_NO_IR | IEEE80211_CHAN_RADAR))) {
			scan_probe(m, c);
			ms = SCAN_ACTIVE;
		}
		UNLOCK(m);
		tsleep_nsec(&m->scan_stop, 0, "wlscan", MSEC_TO_NSEC(ms));
		LOCK(m);
		gone += ms;
		if (m->away && gone >= SCAN_PASSIVE && m->scanning == SCAN_HERE && !m->scan_stop) {
			scan_away(m, 0);
			gone = 0;
			UNLOCK(m);
			tsleep_nsec(&m->scan_stop, 0, "wlscan", MSEC_TO_NSEC(SCAN_HOME));
			LOCK(m);
		}
	}
	if (m->scanning == SCAN_HERE)
		scan_end(m);
	UNLOCK(m);
}

int
lxm_scan(struct lxm *m, const struct lx_scan *s)
{
	int i, e, most = m->wiphy.max_scan_ssids, first = 0, n = s->nssids;

	if (!m->started || m->vif == NULL)
		return (ENXIO);
	if (m->scanning != SCAN_NONE)
		return (EBUSY);
	LOCK(m);
	m->scan_stop = 0;
	m->scan_nfreq = m->scan_next = 0;
	for (i = 0; i < s->nfreqs && i < nitems(m->scan_freq); i++)
		m->scan_freq[m->scan_nfreq++] = s->freqs[i];
	/* with room for one name only, the one that is wanted */
	if (m->ops->hw_scan != NULL && most > 0 && n > most) {
		first = n - most;
		n = most;
	}
	m->scan_nssid = n;
	for (i = 0; i < n; i++) {
		m->scan_ssid[i].ssid_len = s->ssid_len[first + i];
		memcpy(m->scan_ssid[i].ssid, s->ssid[first + i], s->ssid_len[first + i]);
	}
	m->scan_ies_len[0] = s->ies_len[0];
	m->scan_ies_len[1] = s->ies_len[1];
	m->scan_ies = kmalloc(s->ies_len[0] + s->ies_len[1] + 1, GFP_KERNEL);
	m->scan = kzalloc(sizeof(*m->scan) + (m->scan_nfreq + 1) * sizeof(m->scan->req.channels[0]), GFP_KERNEL);
	if (m->scan_ies == NULL || m->scan == NULL) {
		scan_free(m);
		UNLOCK(m);
		return (ENOMEM);
	}
	memcpy(m->scan_ies, s->ies[0], s->ies_len[0]);
	memcpy(m->scan_ies + s->ies_len[0], s->ies[1], s->ies_len[1]);
	e = 1;
	if (m->ops->hw_scan != NULL) {
		m->scanning = SCAN_CARD;
		e = scan_card(m);
	}
	if (e == 1) {		/* the card leaves it to us */
		m->scanning = SCAN_HERE;
		m->scans_here = 1;
		m->scan_next = 0;
		if (m->ops->sw_scan_start != NULL)
			m->ops->sw_scan_start(&m->hw, m->vif, m->vif->addr);
		if (!m->vif->cfg.assoc)
			m->hw.conf.flags |= IEEE80211_CONF_OFFCHANNEL;
		set_filter(m, m->filter | FIF_BCN_PRBRESP_PROMISC);
		schedule_work(&m->scan_work);
		e = 0;
	}
	if (e != 0) {
		m->scanning = SCAN_NONE;
		scan_free(m);
	}
	UNLOCK(m);
	return (e < 0 ? -e : e);
}

void
lxm_scan_stop(struct lxm *m)
{
	int i;

	if (m->scanning == SCAN_NONE)
		return;
	LOCK(m);
	m->scan_stop = 1;
	wakeup(&m->scan_stop);
	if (m->scanning == SCAN_CARD && m->ops->cancel_hw_scan != NULL)
		m->ops->cancel_hw_scan(&m->hw, m->vif);
	UNLOCK(m);
	for (i = 0; i < 20 && m->scanning != SCAN_NONE; i++)
		tsleep_nsec(&m->scanning, 0, "wlscans", MSEC_TO_NSEC(100));
	if (m->scanning != SCAN_NONE) {
		LOCK(m);
		scan_end(m);
		UNLOCK(m);
	}
	cancel_work_sync(&m->scan_work);
	m->scan_stop = 0;
}

void
linuxkpi_ieee80211_scan_completed(struct ieee80211_hw *hw, struct cfg80211_scan_info *info)
{
	struct lxm *m = hw_m(hw);

	if (info != NULL && info->aborted)
		m->scan_next = m->scan_nfreq;
	if (m->scanning == SCAN_CARD)
		schedule_work(&m->scan_work);
}

/* ---- on and off ---- */

static int
vif_new(struct lxm *m)
{
	struct mvif *v = kzalloc(sizeof(*v) + m->hw.vif_data_size, GFP_KERNEL);
	struct mtxq *q;
	int i;

	if (v == NULL)
		return (ENOMEM);
	v->m = m;
	v->wdev.wiphy = &m->wiphy;
	v->wdev.iftype = NL80211_IFTYPE_STATION;
	ether_addr_copy(v->wdev.address, m->wiphy.perm_addr);
	INIT_LIST_HEAD(&v->wdev.list);
	list_add_tail(&v->wdev.list, &m->wiphy.wdev_list);
	v->vif.type = NL80211_IFTYPE_STATION;
	ether_addr_copy(v->vif.addr, m->wiphy.perm_addr);
	ether_addr_copy(v->vif.bss_conf.addr, m->wiphy.perm_addr);
	v->vif.bss_conf.vif = &v->vif;
	v->vif.bss_conf.bssid = v->vif.cfg.ap_addr;
	v->vif.bss_conf.txpower = INT_MIN;	/* not known before there is a channel: 0 would be 0 dBm */
	v->vif.link_conf[0] = &v->vif.bss_conf;
	v->vif.cab_queue = IEEE80211_INVAL_HW_QUEUE;
	for (i = 0; i < IEEE80211_NUM_ACS; i++)
		v->vif.hw_queue[i] = m->hw.queues >= IEEE80211_NUM_ACS ? i : 0;
	m->vif = &v->vif;
	if (m->ops->wake_tx_queue != NULL && (q = kzalloc(txq_size(m), GFP_KERNEL)) != NULL) {
		txq_init(m, q, NULL, 0);
		m->vif->txq = &q->txq;
	}
	return (0);
}

static void
vif_free(struct lxm *m)
{
	struct mvif *v = MVIF(m->vif);

	if (m->vif->txq != NULL) {
		txq_empty(m, m->vif->txq);
		kfree(MTXQ(m->vif->txq));
	}
	list_del_init(&v->wdev.list);
	m->vif = NULL;
	synchronize_rcu();
	kfree(v);
}

/* Before it starts: the address the station has on the air. */
void
lxm_address(struct lxm *m, const unsigned char *a)
{
	if (m->vif == NULL || m->started)
		return;
	ether_addr_copy(MVIF(m->vif)->wdev.address, a);
	ether_addr_copy(m->vif->addr, a);
	ether_addr_copy(m->vif->bss_conf.addr, a);
}

/* The card, the interface, the channel and the queues. */
static int
card_on(struct lxm *m)
{
	int e;

	m->stopped = 0;
	e = m->ops->start(&m->hw);
	if (e == -ERFKILL) {
		printf("%s: the radio is switched off (a key or a switch of the computer)\n", dev_name(m->dev));
		return (-EPERM);
	}
	if (e != 0) {
		printf("%s: the card does not start: error %d\n", dev_name(m->dev), e);
		return (e);
	}
	m->started = 1;
	/* (after a failure start() still finds them, to forget their numbers) */
	m->sta_known = m->vif_known = 0;
	e = m->ops->add_interface(&m->hw, m->vif);
	if (e != 0) {
		printf("%s: no interface: error %d\n", dev_name(m->dev), e);
		m->started = 0;
		m->ops->stop(&m->hw, false);
		return (e);
	}
	m->vif_known = 1;
	m->filter = 0;
	set_filter(m, FIF_ALLMULTI);
	hw_config(m, ~0);
	set_queues(m, NULL);
	if (m->ops->set_rts_threshold != NULL)
		m->ops->set_rts_threshold(&m->hw, -1, m->wiphy.rts_threshold);
	changed(m, BSS_CHANGED_ERP_CTS_PROT | BSS_CHANGED_ERP_PREAMBLE | BSS_CHANGED_ERP_SLOT);
	return (0);
}

int
lxm_start(struct lxm *m)
{
	int e;

	if (m->started || m->dead)
		return (m->dead ? ENXIO : 0);
	LOCK(m);
	e = vif_new(m);
	if (e == 0) {
		/* (never "idle": a card that sleeps by itself has to be waken up in time) */
		m->hw.conf.flags = 0;
		e = card_on(m);
		if (e != 0)
			vif_free(m);
	}
	UNLOCK(m);
	return (e < 0 ? -e : e);
}

void
lxm_stop(struct lxm *m)
{
	if (!m->started)
		return;
	lxm_scan_stop(m);
	LOCK(m);
	leave(m, 1);
	m->vif_known = 0;
	m->ops->remove_interface(&m->hw, m->vif);
	set_filter(m, 0);
	m->started = 0;
	UNLOCK(m);
	flush_workqueue(m->wq);
	LOCK(m);
	linuxkpi_wiphy_work_flush(&m->wiphy, NULL);
	m->ops->stop(&m->hw, false);
	vif_free(m);
	UNLOCK(m);
}

/*
 * The card has been found not to work and the driver has it ready for a new
 * start. It is made as it was, as Linux does, since the driver still has its
 * lists of what there is; then the connection is made again from the start.
 */
static void
again_run(struct work_struct *w)
{
	struct lxm *m = container_of(w, struct lxm, again);
	enum ieee80211_sta_state was;
	int i, e;

	if (!m->started || m->dead) {
		m->restarting = 0;
		return;
	}
	printf("%s: the card is started again\n", dev_name(m->dev));
	flush_workqueue(m->wq);
	LOCK(m);
	if (!m->started)
		goto out;
	for (i = 0; i < NKEYS; i++)
		key_off(m, i, 0);
	was = m->sta_state;
	m->sta_state = IEEE80211_STA_NOTEXIST;
	if (m->sta != NULL)
		for (i = 0; i < TXQS; i++)
			if (m->sta->txq[i] != NULL) {
				txq_empty(m, m->sta->txq[i]);
				MTXQ(m->sta->txq[i])->ampdu = MTXQ(m->sta->txq[i])->held = 0;
			}
	e = card_on(m);
	if (e != 0) {
		/* nothing more can be done with it */
		m->started = 0;
		m->dead = 1;
		if (m->scanning != SCAN_NONE)
			scan_free(m);
		m->scanning = SCAN_NONE;
		UNLOCK(m);
		if (m->net != NULL)
			lxn_event(m->net, LXN_GONE);
		return;
	}
	if (m->ctx != NULL) {
		if (m->ops->add_chanctx != NULL)
			m->ops->add_chanctx(&m->hw, m->ctx);
		if (m->ops->assign_vif_chanctx != NULL)
			m->ops->assign_vif_chanctx(&m->hw, m->vif, &m->vif->bss_conf, m->ctx);
		changed(m, BSS_CHANGED_BSSID | BSS_CHANGED_BASIC_RATES | BSS_CHANGED_BEACON_INT);
		if (m->sta != NULL)
			sta_to(m, was);
		if (m->vif->cfg.assoc)
			changed(m, BSS_CHANGED_ASSOC | BSS_CHANGED_QOS);
	}
	rx_blocks_off(m);
	if (m->ops->reconfig_complete != NULL)
		m->ops->reconfig_complete(&m->hw, IEEE80211_RECONFIG_TYPE_RESTART);
	/* what was being looked for has been lost */
	if (m->scanning == SCAN_CARD) {
		m->scan_next = m->scan_nfreq;
		scan_end(m);
	}
out:
	m->restarting = 0;
	UNLOCK(m);
	if (m->net != NULL)
		lxn_event(m->net, LXN_AGAIN);
}

void
linuxkpi_ieee80211_restart_hw(struct ieee80211_hw *hw)
{
	struct lxm *m = hw_m(hw);

	m->stopped = ~0UL;
	m->restarting = 1;
	schedule_work(&m->again);
}

/* ---- the card and its interface ---- */

static void
caps(struct lxm *m, struct lx_caps *c)
{
	struct ieee80211_supported_band *b, *b2 = m->wiphy.bands[NL80211_BAND_2GHZ], *b5 = m->wiphy.bands[NL80211_BAND_5GHZ];
	const struct ieee80211_sta_he_cap *he = NULL, *he2 = NULL;
	struct ieee80211_channel *ch;
	int i, k;

	memset(c, 0, sizeof(*c));
	c->name = lx_family;
	memcpy(c->addr, m->wiphy.perm_addr, 6);
	if (is_zero_ether_addr(c->addr) && m->wiphy.n_addresses > 0)
		memcpy(c->addr, m->wiphy.addresses[0].addr, 6);
	memcpy(m->wiphy.perm_addr, c->addr, 6);
	for (k = 0; k < 2; k++) {
		if ((b = k == 0 ? b2 : b5) == NULL)
			continue;
		for (i = 0; i < b->n_channels && c->nchans < nitems(c->chans); i++) {
			struct lx_chan *o = &c->chans[c->nchans];

			ch = &b->channels[i];
			if (ch->flags & IEEE80211_CHAN_DISABLED)
				continue;
			o->freq = ch->center_freq;
			o->number = linuxkpi_ieee80211_frequency_to_channel(ch->center_freq, 0);
			o->band = k == 0 ? LX_BAND2 : LX_BAND5;
			o->passive = (ch->flags & (IEEE80211_CHAN_NO_IR | IEEE80211_CHAN_RADAR)) != 0;
			o->ht40 = b->ht_cap.ht_supported && (b->ht_cap.cap & IEEE80211_HT_CAP_SUP_WIDTH_20_40) &&
			    (ch->flags & IEEE80211_CHAN_NO_HT40) != IEEE80211_CHAN_NO_HT40;
			o->vht80 = o->ht40 && b->vht_cap.vht_supported && k == 1 && !(ch->flags & IEEE80211_CHAN_NO_80MHZ);
			o->vht160 = o->vht80 && (b->vht_cap.cap & IEEE80211_VHT_CAP_SUPP_CHAN_WIDTH_MASK) != 0 && !(ch->flags & IEEE80211_CHAN_NO_160MHZ);
			c->nchans++;
		}
	}
	if (b2 != NULL && b2->n_bitrates > 0 && b2->bitrates[0].bitrate == 10)
		c->cck = 1;
	b = b5 != NULL && b5->ht_cap.ht_supported ? b5 : b2;
	if (b != NULL && b->ht_cap.ht_supported) {
		c->ht = b->ht_cap.cap;
		if (b2 != NULL && b2->ht_cap.ht_supported)
			c->ht |= b2->ht_cap.cap & (IEEE80211_HT_CAP_DSSSCCK40 | IEEE80211_HT_CAP_SUP_WIDTH_20_40);
		memcpy(c->ht_mcs, b->ht_cap.mcs.rx_mask, 10);
		c->ht_ampdu = b->ht_cap.ampdu_factor | b->ht_cap.ampdu_density << 2;
		c->ht_tx = b->ht_cap.mcs.tx_params;
	}
	if (b5 != NULL && b5->vht_cap.vht_supported) {
		c->has_vht = 1;
		c->vht = b5->vht_cap.cap;
		c->vht_rx = le16_to_cpu(b5->vht_cap.vht_mcs.rx_mcs_map);
		c->vht_tx = le16_to_cpu(b5->vht_cap.vht_mcs.tx_mcs_map);
		c->vht_rx_max = le16_to_cpu(b5->vht_cap.vht_mcs.rx_highest);
		c->vht_tx_max = le16_to_cpu(b5->vht_cap.vht_mcs.tx_highest);
	}
	if (b5 != NULL)
		he = ieee80211_get_he_iftype_cap(b5, NL80211_IFTYPE_STATION);
	if (b2 != NULL)
		he2 = ieee80211_get_he_iftype_cap(b2, NL80211_IFTYPE_STATION);
	if (he == NULL) {
		he = he2;
		he2 = NULL;
	}
	if (he != NULL && he->has_he) {
		c->has_he = 1;
		memcpy(c->he_mac, he->he_cap_elem.mac_cap_info, 6);
		memcpy(c->he_phy, he->he_cap_elem.phy_cap_info, 11);
		if (he2 != NULL)
			c->he_phy[0] |= he2->he_cap_elem.phy_cap_info[0] & IEEE80211_HE_PHY_CAP0_CHANNEL_WIDTH_SET_40MHZ_IN_2G;
		c->he_phy[6] &= ~IEEE80211_HE_PHY_CAP6_PPE_THRESHOLD_PRESENT;	/* they are not told */
		c->he_rx80 = le16_to_cpu(he->he_mcs_nss_supp.rx_mcs_80);
		c->he_tx80 = le16_to_cpu(he->he_mcs_nss_supp.tx_mcs_80);
		c->he_rx160 = le16_to_cpu(he->he_mcs_nss_supp.rx_mcs_160);
		c->he_tx160 = le16_to_cpu(he->he_mcs_nss_supp.tx_mcs_160);
	}
	c->ampdu = ieee80211_hw_check(&m->hw, AMPDU_AGGREGATION);
	c->own_ba = c->ampdu && ieee80211_hw_check(&m->hw, TX_AMPDU_SETUP_IN_HW);
	c->mfp = ieee80211_hw_check(&m->hw, MFP_CAPABLE);
}

int
linuxkpi_ieee80211_ifattach(struct ieee80211_hw *hw)
{
	struct lxm *m = hw_m(hw);
	struct lx_caps *c;
	int i;

	if (m->ops->tx == NULL || m->ops->start == NULL || m->ops->add_interface == NULL)
		return (-EINVAL);
	for (i = 0; i < NUM_NL80211_BANDS && m->hw.conf.chandef.chan == NULL; i++)
		if (m->wiphy.bands[i] != NULL && m->wiphy.bands[i]->n_channels > 0) {
			chandef_of(m, &m->home, m->wiphy.bands[i]->channels[0].center_freq, 0, 0);
			conf_channel(m, &m->home);
		}
	if (m->hw.conf.chandef.chan == NULL)
		return (-EINVAL);
	m->wants_ba = ieee80211_hw_check(hw, AMPDU_AGGREGATION) && !ieee80211_hw_check(hw, HAS_RATE_CONTROL) &&
	    !ieee80211_hw_check(hw, TX_AMPDU_SETUP_IN_HW);
	if ((c = kmalloc(sizeof(*c), GFP_KERNEL)) == NULL)
		return (-ENOMEM);
	caps(m, c);
	m->net = lxn_attach(m, m->dev, c);
	kfree(c);
	return (m->net == NULL ? -ENOMEM : 0);
}

void
linuxkpi_ieee80211_unregister_hw(struct ieee80211_hw *hw)
{
	struct lxm *m = hw_m(hw);
	struct lxn *n = m->net;

	if (n != NULL) {
		if (lx_starts_anew)
			lxn_park(n);
		else
			lxn_detach(n);	/* which stops it */
		m->net = NULL;
	}
	m->dead = 1;
	cancel_work_sync(&m->again);
	m->rfkill_poll = 0;
	cancel_delayed_work_sync(&m->rfkill);
	cancel_work_sync(&m->scan_work);
	flush_workqueue(m->wq);
}

/* ---- what a driver asks ---- */

void linuxkpi_ieee80211_beacon_loss(struct ieee80211_vif *v) { if (MVIF(v)->m->net != NULL) lxn_event(MVIF(v)->m->net, LXN_BEACONS); }
void linuxkpi_ieee80211_connection_loss(struct ieee80211_vif *v) { if (MVIF(v)->m->net != NULL) lxn_event(MVIF(v)->m->net, LXN_GONE); }
struct wireless_dev *linuxkpi_ieee80211_vif_to_wdev(struct ieee80211_vif *v) { return (v == NULL ? NULL : &MVIF(v)->wdev); }

struct ieee80211_sta *
linuxkpi_ieee80211_find_sta(struct ieee80211_vif *v, const u8 *a)
{
	struct lxm *m;

	if (v == NULL)
		return (NULL);
	m = MVIF(v)->m;
	return (m->sta != NULL && m->sta_known && ether_addr_equal(m->sta->addr, a) ? m->sta : NULL);
}

struct ieee80211_sta *
linuxkpi_ieee80211_find_sta_by_ifaddr(struct ieee80211_hw *hw, const uint8_t *a, const uint8_t *ours)
{
	struct lxm *m = hw_m(hw);

	if (m->vif == NULL || (ours != NULL && !ether_addr_equal(ours, m->vif->addr)))
		return (NULL);
	return (linuxkpi_ieee80211_find_sta(m->vif, a));
}

void
linuxkpi_ieee80211_iterate_interfaces(struct ieee80211_hw *hw, enum ieee80211_iface_iter f, void (*fn)(void *, uint8_t *, struct ieee80211_vif *), void *a)
{
	struct lxm *m = hw_m(hw);

	if (m->vif == NULL)
		return;
	if (!m->vif_known && (f & (IEEE80211_IFACE_ITER_ACTIVE | IEEE80211_IFACE_SKIP_SDATA_NOT_IN_DRIVER)) && !(f & IEEE80211_IFACE_ITER_RESUME_ALL))
		return;
	fn(a, m->vif->addr, m->vif);
}

void
linuxkpi_ieee80211_iterate_keys(struct ieee80211_hw *hw, struct ieee80211_vif *v, void (*fn)(struct ieee80211_hw *, struct ieee80211_vif *, struct ieee80211_sta *, struct ieee80211_key_conf *, void *), void *a, bool rcu)
{
	struct lxm *m = hw_m(hw);
	int i;

	if (m->vif == NULL || (v != NULL && v != m->vif))
		return;
	for (i = 0; i < NKEYS; i++)
		if (m->keys[i].k != NULL)
			fn(hw, m->vif, i == 0 ? m->sta : NULL, m->keys[i].k, a);
}

void
linuxkpi_ieee80211_iterate_chan_contexts(struct ieee80211_hw *hw, void (*fn)(struct ieee80211_hw *, struct ieee80211_chanctx_conf *, void *), void *a)
{
	if (hw_m(hw)->ctx != NULL)
		fn(hw, hw_m(hw)->ctx, a);
}

void
linuxkpi_ieee80211_iterate_stations_atomic(struct ieee80211_hw *hw, void (*fn)(void *, struct ieee80211_sta *), void *a)
{
	struct lxm *m = hw_m(hw);

	if (m->sta != NULL && m->sta_known)
		fn(a, m->sta);
}

uint8_t
linuxkpi_ieee80211_get_tid(struct ieee80211_hdr *h, bool other)
{
	if (!ieee80211_is_data_qos(h->frame_control))
		return (other ? IEEE80211_NUM_TIDS : 0);
	return (*ieee80211_get_qos_ctl(h) & IEEE80211_QOS_CTL_TID_MASK);
}

bool
linuxkpi_ieee80211_is_ie_id_in_ie_buf(const u8 id, const u8 *ids, size_t n)
{
	while (n-- > 0)
		if (*ids++ == id)
			return (true);
	return (false);
}

bool
linuxkpi_ieee80211_ie_advance(size_t *x, const u8 *ies, size_t n)
{
	if (*x + 2 > n || *x + 2 + ies[*x + 1] > n)
		return (false);
	*x += 2 + ies[*x + 1];
	return (true);
}

/* ---- small frames for the firmware ---- */

static struct sk_buff *
frame_new(struct ieee80211_hw *hw, size_t n)
{
	struct sk_buff *s = alloc_skb(hw->extra_tx_headroom + n + 32, GFP_ATOMIC);

	if (s != NULL)
		skb_reserve(s, roundup2(hw->extra_tx_headroom, 4));
	return (s);
}

/* A frame of our own, to the access point, past the queues. */
static void
send_own(struct lxm *m, struct sk_buff *s, int tid, int ac)
{
	struct ieee80211_tx_info *info = IEEE80211_SKB_CB(s);

	memset(info, 0, sizeof(*info));
	info->band = m->home.chan->band;
	info->control.vif = m->vif;
	info->flags = IEEE80211_TX_INTFL_DONT_ENCRYPT | IEEE80211_TX_CTL_FIRST_FRAGMENT;
	s->priority = tid;
	s->protocol = htons(ETH_P_802_3);
	skb_reset_mac_header(s);
	skb_set_queue_mapping(s, ac);
	info->hw_queue = m->vif->hw_queue[ac];
	lx_rate_choose(&m->hw, m->sta, s, info);
	drv_tx(m, m->sta, s);
}

/* Frames were given up: the access point need not wait for those before `ssn' (shifted already). */
void
linuxkpi_ieee80211_send_bar(struct ieee80211_vif *v, uint8_t *ra, uint16_t tid, uint16_t ssn)
{
	struct lxm *m = MVIF(v)->m;
	struct ieee80211_frame_bar *b;
	struct sk_buff *s;

	if (!m->started || m->dead || !m->sta_known || m->sta == NULL || m->home.chan == NULL || tid >= 8 || m->sta->txq[tid] == NULL ||
	    (s = frame_new(&m->hw, sizeof(*b))) == NULL)
		return;
	b = skb_put_zero(s, sizeof(*b));
	b->i_fc[0] = IEEE80211_FC0_TYPE_CTL | IEEE80211_FC0_SUBTYPE_BAR;
	memcpy(b->i_ra, ra, ETH_ALEN);
	memcpy(b->i_ta, v->addr, ETH_ALEN);
	b->i_ctl = htole16(0x0004 | tid << 12);		/* compressed */
	b->i_seq = htole16(ssn);
	send_own(m, s, tid, m->sta->txq[tid]->ac);
}

/* The card has one antenna less for a while: how many streams the access point may send. */
void
linuxkpi_ieee80211_request_smps(struct ieee80211_vif *v, enum ieee80211_smps_mode smps)
{
	struct lxm *m = MVIF(v)->m;
	struct ieee80211_hdr_3addr *h;
	struct sk_buff *s;
	uint8_t *p;

	if (!m->started || m->dead || !v->cfg.assoc || m->sta == NULL || m->home.chan == NULL || !m->sta->deflink.ht_cap.ht_supported ||
	    (s = frame_new(&m->hw, sizeof(*h) + 3)) == NULL)
		return;
	h = skb_put_zero(s, sizeof(*h));
	h->frame_control = cpu_to_le16(IEEE80211_FTYPE_MGMT | IEEE80211_STYPE_ACTION);
	memcpy(h->addr1, v->cfg.ap_addr, ETH_ALEN);
	memcpy(h->addr2, v->addr, ETH_ALEN);
	memcpy(h->addr3, v->cfg.ap_addr, ETH_ALEN);
	p = skb_put(s, 3);
	p[0] = 7;		/* HT (never protected) */
	p[1] = 1;		/* SM power save */
	p[2] = smps == IEEE80211_SMPS_STATIC ? 1 : smps == IEEE80211_SMPS_DYNAMIC ? 3 : 0;
	send_own(m, s, 7, IEEE80211_AC_VO);
}

struct sk_buff *
linuxkpi_ieee80211_pspoll_get(struct ieee80211_hw *hw, struct ieee80211_vif *v)
{
	struct sk_buff *s = frame_new(hw, 16);
	uint8_t *p;
	uint16_t aid = v->cfg.aid | 0xc000;

	if (s == NULL)
		return (NULL);
	p = skb_put_zero(s, 16);
	*(__le16 *)p = cpu_to_le16(0x00a4);
	*(__le16 *)(p + 2) = cpu_to_le16(aid);
	memcpy(p + 4, v->cfg.ap_addr, ETH_ALEN);
	memcpy(p + 10, v->addr, ETH_ALEN);
	return (s);
}

struct sk_buff *
linuxkpi_ieee80211_nullfunc_get(struct ieee80211_hw *hw, struct ieee80211_vif *v, int link, bool qos_ok)
{
	struct lxm *m = hw_m(hw);
	int qos = qos_ok && m->sta != NULL && m->sta->wme, n = qos ? 26 : 24;
	struct sk_buff *s = frame_new(hw, n);
	struct ieee80211_hdr_3addr *h;

	if (s == NULL)
		return (NULL);
	h = skb_put_zero(s, n);
	h->frame_control = cpu_to_le16(IEEE80211_FTYPE_DATA | (qos ? IEEE80211_STYPE_QOS_NULLFUNC : 0x0040) | IEEE80211_FCTL_TODS);
	memcpy(h->addr1, v->cfg.ap_addr, ETH_ALEN);
	memcpy(h->addr2, v->addr, ETH_ALEN);
	memcpy(h->addr3, v->cfg.ap_addr, ETH_ALEN);
	if (qos)
		((uint8_t *)h)[24] = 7;
	return (s);
}

struct sk_buff *
linuxkpi_ieee80211_probereq_get(struct ieee80211_hw *hw, const uint8_t *from, const uint8_t *ssid, size_t len, size_t more)
{
	struct sk_buff *s = frame_new(hw, 24 + 2 + len + more);
	struct ieee80211_hdr_3addr *h;
	uint8_t *p;

	if (s == NULL)
		return (NULL);
	h = skb_put_zero(s, 24);
	h->frame_control = cpu_to_le16(IEEE80211_FTYPE_MGMT | IEEE80211_STYPE_PROBE_REQ);
	memset(h->addr1, 0xff, ETH_ALEN);
	memcpy(h->addr2, from, ETH_ALEN);
	memset(h->addr3, 0xff, ETH_ALEN);
	p = skb_put(s, 2 + len);
	p[0] = WLAN_EID_SSID;
	p[1] = len;
	if (len > 0)
		memcpy(p + 2, ssid, len);
	return (s);
}

/* The driver sends one of its own by itself. */
bool
linuxkpi_ieee80211_tx_prepare_skb(struct ieee80211_hw *hw, struct ieee80211_vif *v, struct sk_buff *s, int band, struct ieee80211_sta **sta)
{
	struct ieee80211_tx_info *info = IEEE80211_SKB_CB(s);

	memset(info, 0, sizeof(*info));
	info->band = band;
	info->control.vif = v;
	info->flags = IEEE80211_TX_INTFL_DONT_ENCRYPT;
	info->hw_queue = v->hw_queue[IEEE80211_AC_VO];
	skb_set_queue_mapping(s, IEEE80211_AC_VO);
	s->priority = 7;
	lx_rate_choose(hw, NULL, s, info);
	if (sta != NULL)
		*sta = NULL;
	return (true);
}

/* Received last, in Mbit/s; 0: nothing yet. */
int
lxm_rate(struct lxm *m)
{
	struct ieee80211_rx_status *st = &m->last;
	struct ieee80211_supported_band *b;
	struct rate_info r;

	if (st->freq == 0)
		return (0);
	memset(&r, 0, sizeof(r));
	r.bw = st->bw;
	r.mcs = st->rate_idx;
	r.nss = st->nss;
	switch (st->encoding) {
	case RX_ENC_HT: r.flags = RATE_INFO_FLAGS_MCS; break;
	case RX_ENC_VHT: r.flags = RATE_INFO_FLAGS_VHT_MCS; break;
	case RX_ENC_HE: r.flags = RATE_INFO_FLAGS_HE_MCS; r.he_gi = st->he_gi; break;
	case RX_ENC_EHT: r.flags = RATE_INFO_FLAGS_EHT_MCS; r.he_gi = st->eht.gi; break;
	default:
		b = st->band < NUM_NL80211_BANDS ? m->wiphy.bands[st->band] : NULL;
		return (b != NULL && st->rate_idx < b->n_bitrates ? b->bitrates[st->rate_idx].bitrate / 10 : 0);
	}
	if (st->enc_flags & RX_ENC_FLAG_SHORT_GI)
		r.flags |= RATE_INFO_FLAGS_SHORT_GI;
	return (linuxkpi_cfg80211_calculate_bitrate(&r) / 10);
}

/* Whether the driver itself says when the access point is gone. */
int
lxm_watches(struct lxm *m)
{
	return (m->vif != NULL && ((m->vif->driver_flags & IEEE80211_VIF_BEACON_FILTER) || ieee80211_hw_check(&m->hw, CONNECTION_MONITOR)));
}

void
linuxkpi_ieee80211_purge_tx_queue(struct ieee80211_hw *hw, struct sk_buff_head *q)
{
	struct sk_buff *s;

	while ((s = __skb_dequeue(q)) != NULL)
		kfree_skb(s);
}

/* What was chosen when the frame came in; the rest from the table of the driver, where it has one. */
void
linuxkpi_ieee80211_get_tx_rates(struct ieee80211_sta *sta, struct sk_buff *s, struct ieee80211_tx_rate *o, int n)
{
	struct ieee80211_tx_info *info = IEEE80211_SKB_CB(s);
	int i;

	if (info->control.rates[0].idx < 0 && sta != NULL && sta->rates != NULL) {
		for (i = 0; i < n; i++) {
			o[i].idx = i < 4 ? sta->rates->rate[i].idx : -1;
			o[i].count = i < 4 ? sta->rates->rate[i].count : 0;
			o[i].flags = i < 4 ? sta->rates->rate[i].flags : 0;
		}
		return;
	}
	for (i = 0; i < n; i++)
		if (i < nitems(info->control.rates))
			o[i] = info->control.rates[i];
		else {
			o[i].idx = -1;
			o[i].count = 0;
			o[i].flags = 0;
		}
}

/* The switch of the radio, where the driver has to look at it. */
static void
rfkill_run(struct work_struct *w)
{
	struct lxm *m = container_of(w, struct lxm, rfkill.work);

	if (!m->rfkill_poll || m->dead || m->ops->rfkill_poll == NULL)
		return;
	LOCK(m);
	if (m->started)
		m->ops->rfkill_poll(&m->hw);
	UNLOCK(m);
	schedule_delayed_work(&m->rfkill, 2 * HZ);
}

void
linuxkpi_wiphy_rfkill_poll(struct wiphy *w, bool on)
{
	struct lxm *m = wiphy_m(w);

	if (m->rfkill_poll == on)
		return;
	m->rfkill_poll = on;
	if (on)
		schedule_delayed_work(&m->rfkill, HZ);
	else
		cancel_delayed_work(&m->rfkill);
}

/* What a driver says about where which channel may be used. */
void
linuxkpi_wiphy_regulatory(struct wiphy *w, const struct linuxkpi_ieee80211_regdomain *r)
{
	struct ieee80211_channel *c;
	const struct ieee80211_reg_rule *u;
	int b, i, k, f;

	for (b = 0; b < NUM_NL80211_BANDS; b++)
		for (i = 0; w->bands[b] != NULL && i < w->bands[b]->n_channels; i++) {
			c = &w->bands[b]->channels[i];
			f = c->center_freq * 1000;
			for (k = 0, u = NULL; k < r->n_reg_rules && u == NULL; k++)
				if (f - 10000 >= r->reg_rules[k].freq_range.start_freq_khz && f + 10000 <= r->reg_rules[k].freq_range.end_freq_khz)
					u = &r->reg_rules[k];
			if (u == NULL) {
				c->flags |= IEEE80211_CHAN_DISABLED;
				continue;
			}
			if (u->flags & NL80211_RRF_NO_IR)
				c->flags |= IEEE80211_CHAN_NO_IR;
			if (u->flags & NL80211_RRF_DFS)
				c->flags |= IEEE80211_CHAN_RADAR;
			if (u->flags & NL80211_RRF_NO_OFDM)
				c->flags |= IEEE80211_CHAN_NO_OFDM;
			if (u->freq_range.max_bandwidth_khz < 40000)
				c->flags |= IEEE80211_CHAN_NO_HT40;
			if (u->freq_range.max_bandwidth_khz < 80000)
				c->flags |= IEEE80211_CHAN_NO_80MHZ;
			if (u->freq_range.max_bandwidth_khz < 160000)
				c->flags |= IEEE80211_CHAN_NO_160MHZ;
		}
}

void
linuxkpi_ieee80211_rx_ba_offl(struct ieee80211_vif *v, uint8_t tid, bool on)
{
	struct lxm *m = MVIF(v)->m;

	if (m->net != NULL && tid < 8)
		lxn_ba_offl(m->net, tid, on);
}

void
linuxkpi_wiphy_rfkill(struct wiphy *w, bool blocked)
{
	if (w->rfkill == blocked)
		return;
	w->rfkill = blocked;
	printf("%s: the switch of the radio is %s\n", w->dev != NULL ? dev_name(w->dev) : lx_family, blocked ? "off" : "on");
}
