/*
 * A card that does not exist, with a driver as Linux's are written: the test
 * of ../core, which cannot be tested with a real card in a virtual machine.
 * The radio and the access points at the other end are those of the kernel's
 * own simulated card (kernel/src/drivers/net/wlsim.rs).
 *
 * Boot option wlansim=linux, and wlansimflags=N for what the card does:
 *	1	it encrypts and decrypts nothing itself
 *	2	it scans by itself
 *	4	it leaves the choice of the rate to mac80211
 *	8	it has channel contexts
 *	32	its firmware fails, 3 s after each time it has joined a network
 *	(a scan by software and channel contexts, 8 without 2, do not go together)
 *	16	it is sent frames by tx only, without queues (as ath9k's USB cards)
 *	64	with 4: it has a table of the rates for each station (as MediaTek's)
 *	128	its driver is ready 2 s after it has been loaded
 *	256	its firmware agrees by itself to receive A-MPDUs
 *	512	what it decrypts comes without number, sum and the bit "protected" (as ath10k's)
 */
#include <linux/module.h>
#include <linux/skbuff.h>
#include <linux/workqueue.h>
#include <linux/etherdevice.h>
#include <net/mac80211.h>
#include <crypto/aes.h>

int	freetnu_wlsim_probe(uint8_t *);
void	freetnu_wlsim_tx(const void *, size_t);
size_t	freetnu_wlsim_rx(void *, size_t, int *);
void	freetnu_wlsim_channel(int);
uint64_t freetnu_option_num(const char *);

#define F_NOKEYS	1
#define F_SCAN		2
#define F_NORATE	4
#define F_CTX		8
#define F_PLAIN		16
#define F_FAILS		32
#define F_TABLE		64
#define F_LATER		128
#define F_AGREES	256
#define F_STRIPS	512

struct sim {
	struct ieee80211_hw	*hw;
	int			 on, freq, associated, adds, stas;
	struct ieee80211_vif	*vif;
	struct ieee80211_sta	*sta;
	struct ieee80211_key_conf *keys[8];	/* 0-3 the group's, 4-7 ours */
	struct delayed_work	 rx, scan, fail, ready;
	struct work_struct	 tx;
	struct cfg80211_scan_request *req;
	int			 at, away;
	struct ieee80211_channel *now, *home;	/* where it is, where the access point is during a scan */
	uint8_t			 frame[4096];
};

static struct device sim_dev = { .dv_xname = "wlsimlx0" };
static struct sim *the_sim;
static int flags;

/* ---- CCMP, as the hardware would do it ---- */

static void
ccmp(const uint8_t *key, const uint8_t *hdr, int hlen, const uint8_t pn[6], uint8_t *data, int len, uint8_t mic[8], int encrypt)
{
	AES_CTX ctx;
	uint8_t aad[32], nonce[13], x[16], b[16], a[16], s0[16];
	int n = 0, i, qos = ieee80211_is_data_qos(((const struct ieee80211_hdr *)hdr)->frame_control);
	int mgmt = ieee80211_is_mgmt(((const struct ieee80211_hdr *)hdr)->frame_control);

	AES_Setkey(&ctx, key, 16);
	aad[n++] = mgmt ? hdr[0] : hdr[0] & 0x8f;
	aad[n++] = (hdr[1] & 0xc7) | 0x40;
	memcpy(aad + n, hdr + 4, 18); n += 18;
	aad[n++] = hdr[22] & 0x0f;
	aad[n++] = 0;
	if (qos) {
		aad[n++] = hdr[hlen - 2] & 0x0f;
		aad[n++] = 0;
	}
	nonce[0] = (qos ? hdr[hlen - 2] & 0x0f : 0) | (mgmt ? 0x10 : 0);
	memcpy(nonce + 1, hdr + 10, 6);
	for (i = 0; i < 6; i++)
		nonce[7 + i] = pn[5 - i];
	b[0] = 0x59;
	memcpy(b + 1, nonce, 13);
	b[14] = len >> 8; b[15] = len;
	AES_Encrypt(&ctx, b, x);
	memset(b, 0, 16);
	b[1] = n;
	memcpy(b + 2, aad, 14);
	for (i = 0; i < 16; i++) x[i] ^= b[i];
	AES_Encrypt(&ctx, x, x);
	memset(b, 0, 16);
	memcpy(b, aad + 14, n - 14);
	for (i = 0; i < 16; i++) x[i] ^= b[i];
	AES_Encrypt(&ctx, x, x);
	a[0] = 1;
	memcpy(a + 1, nonce, 13);
	a[14] = a[15] = 0;
	AES_Encrypt(&ctx, a, s0);
	for (n = 0; n < len; n += 16) {
		int j, k = min(16, len - n);

		a[14] = (n / 16 + 1) >> 8; a[15] = n / 16 + 1;
		AES_Encrypt(&ctx, a, b);
		for (j = 0; j < k; j++) {
			uint8_t in = data[n + j], out = in ^ b[j];

			x[j] ^= encrypt ? in : out;
			data[n + j] = out;
		}
		AES_Encrypt(&ctx, x, x);
	}
	for (i = 0; i < 8; i++)
		mic[i] = x[i] ^ s0[i];
}

/* ---- sending ---- */

static void
sim_send(struct sim *s, struct sk_buff *skb)
{
	struct ieee80211_tx_info *info = IEEE80211_SKB_CB(skb);
	struct ieee80211_hdr *h = (void *)skb->data;
	struct ieee80211_key_conf *k = info->control.hw_key;
	int hlen = ieee80211_hdrlen(h->frame_control);

	if (k != NULL) {
		uint8_t *iv = skb->data + hlen, pn[6] = { iv[0], iv[1], iv[4], iv[5], iv[6], iv[7] };

		if (!(k->flags & IEEE80211_KEY_FLAG_GENERATE_IV))
			panic("wlsimlx: no IV");
		ccmp(k->key, skb->data, hlen, pn, iv + 8, skb->len - hlen - 8, skb_put(skb, 8), 1);
	}
	if (skb->len <= 2400)
		freetnu_wlsim_tx(skb->data, skb->len);
	if (k != NULL)
		skb_trim(skb, skb->len - 8);
	if ((flags & F_TABLE) && info->control.rates[0].idx < 0)
		ieee80211_get_tx_rates(info->control.vif, the_sim->sta, skb, info->control.rates, 1);
	if (flags & F_NORATE) {
		if (info->control.rates[0].idx < 0)
			panic("wlsimlx: no rate");
		info->status.rates[0].count = 1;
		info->status.rates[1].idx = -1;
	}
	info->flags |= IEEE80211_TX_STAT_ACK;
	if (info->flags & IEEE80211_TX_CTL_AMPDU) {
		info->flags |= IEEE80211_TX_STAT_AMPDU;
		info->status.ampdu_len = info->status.ampdu_ack_len = 1;
	}
	ieee80211_tx_status_skb(s->hw, skb);
	mod_delayed_work(system_wq, &s->rx, 0);
}

static void
sim_tx(struct ieee80211_hw *hw, struct ieee80211_tx_control *c, struct sk_buff *skb)
{
	sim_send(hw->priv, skb);
}

static void
sim_tx_work(struct work_struct *w)
{
	struct sim *s = container_of(w, struct sim, tx);
	struct ieee80211_txq *q;
	struct sk_buff *skb;
	int ac;

	for (ac = 0; ac < 4; ac++) {
		ieee80211_txq_schedule_start(s->hw, ac);
		while ((q = ieee80211_next_txq(s->hw, ac)) != NULL) {
			while ((skb = ieee80211_tx_dequeue(s->hw, q)) != NULL)
				sim_send(s, skb);
			ieee80211_return_txq(s->hw, q, false);
		}
		ieee80211_txq_schedule_end(s->hw, ac);
	}
}

static void
sim_wake(struct ieee80211_hw *hw, struct ieee80211_txq *q)
{
	struct sim *s = hw->priv;

	schedule_work(&s->tx);
}

/* ---- receiving ---- */

static void
sim_rx_work(struct work_struct *w)
{
	struct sim *s = container_of(w, struct sim, rx.work);
	struct ieee80211_rx_status st;
	struct ieee80211_key_conf *k;
	struct ieee80211_hdr *h;
	struct sk_buff *skb;
	uint8_t mic[8], *iv;
	size_t n;
	int hlen, dbm;

	while (s->on && (n = freetnu_wlsim_rx(s->frame, sizeof(s->frame), &dbm)) != 0) {
		skb = dev_alloc_skb(n + 32);
		if (skb == NULL)
			break;
		skb_put_data(skb, s->frame, n);
		memset(&st, 0, sizeof(st));
		st.freq = s->freq;
		st.band = NL80211_BAND_2GHZ;
		st.signal = dbm;
		st.rate_idx = 4;
		h = (void *)skb->data;
		hlen = ieee80211_hdrlen(h->frame_control);
		if (ieee80211_has_protected(h->frame_control) && n > hlen + 16) {
			iv = skb->data + hlen;
			k = s->keys[(iv[3] >> 6) + (is_multicast_ether_addr(h->addr1) ? 0 : 4)];
			if (k != NULL) {
				uint8_t pn[6] = { iv[0], iv[1], iv[4], iv[5], iv[6], iv[7] };

				ccmp(k->key, skb->data, hlen, pn, iv + 8, n - hlen - 16, mic, 0);
				if (memcmp(mic, skb->data + n - 8, 8) != 0) {
					printf("wlsimlx: a frame that does not decrypt\n");
					dev_kfree_skb_any(skb);
					continue;
				}
				st.flag |= RX_FLAG_DECRYPTED | RX_FLAG_MMIC_STRIPPED;
				if ((flags & F_STRIPS) && ieee80211_is_data(h->frame_control)) {
					st.flag |= RX_FLAG_IV_STRIPPED | RX_FLAG_MIC_STRIPPED;
					h->frame_control &= ~cpu_to_le16(IEEE80211_FCTL_PROTECTED);
					memmove(skb->data + 8, skb->data, hlen);
					skb_pull(skb, 8);
					skb_trim(skb, skb->len - 8);
				}
			}
		}
		memcpy(IEEE80211_SKB_RXCB(skb), &st, sizeof(st));
		ieee80211_rx_irqsafe(s->hw, skb);
	}
	if (s->on)
		mod_delayed_work(system_wq, &s->rx, msecs_to_jiffies(10));
}

/* ---- the rest ---- */

static void
sim_channel(struct sim *s, struct linuxkpi_ieee80211_channel *c)
{
	s->now = c;
	s->freq = c->center_freq;
	freetnu_wlsim_channel(c->hw_value);
}

static int
sim_start(struct ieee80211_hw *hw)
{
	struct sim *s = hw->priv;

	s->on = 1;
	schedule_delayed_work(&s->rx, 1);
	return (0);
}

static void
sim_stop(struct ieee80211_hw *hw, bool suspend)
{
	struct sim *s = hw->priv;

	s->on = 0;
	cancel_delayed_work_sync(&s->rx);
	cancel_delayed_work_sync(&s->scan);
	cancel_work_sync(&s->tx);
	if (s->adds != 0 || s->stas != 0 || s->associated)
		printf("wlsimlx: stopped with %d interfaces, %d stations, %d associations\n", s->adds, s->stas, s->associated);
}

static int
sim_config(struct ieee80211_hw *hw, int link, u32 what)
{
	if (what & IEEE80211_CONF_CHANGE_CHANNEL)
		sim_channel(hw->priv, hw->conf.chandef.chan);
	return (0);
}

static int
sim_add(struct ieee80211_hw *hw, struct ieee80211_vif *v)
{
	struct sim *s = hw->priv;

	s->vif = v;
	s->adds++;
	return (0);
}

static void
sim_remove(struct ieee80211_hw *hw, struct ieee80211_vif *v)
{
	struct sim *s = hw->priv;

	s->vif = NULL;
	s->adds--;
}

static void
sim_filter(struct ieee80211_hw *hw, unsigned int changed, unsigned int *all, u64 mc)
{
	*all &= FIF_ALLMULTI | FIF_BCN_PRBRESP_PROMISC;
}

/* It knows nothing any more of what it has been told. */
static void
sim_fail_work(struct work_struct *w)
{
	struct sim *s = container_of(w, struct sim, fail.work);

	if (!s->on)
		return;
	printf("wlsimlx: its firmware has failed\n");
	s->on = s->associated = s->adds = s->stas = 0;
	s->sta = NULL;
	s->req = NULL;
	memset(s->keys, 0, sizeof(s->keys));
	ieee80211_restart_hw(s->hw);
}

static int
sim_sta_state(struct ieee80211_hw *hw, struct ieee80211_vif *v, struct ieee80211_sta *sta, enum ieee80211_sta_state o, enum ieee80211_sta_state n)
{
	struct sim *s = hw->priv;

	if (n - o != 1 && o - n != 1)
		panic("wlsimlx: station from state %d to %d", o, n);
	if (o == IEEE80211_STA_NOTEXIST) {
		s->sta = sta;
		s->stas++;
	} else if (n == IEEE80211_STA_NOTEXIST) {
		s->sta = NULL;
		s->stas--;
	}
	if (n == IEEE80211_STA_AUTHORIZED)
		printf("wlsimlx: authorized%s\n", sta->deflink.ht_cap.ht_supported ? ", 802.11n" : "");
	if (n == IEEE80211_STA_AUTHORIZED && (flags & F_AGREES))
		ieee80211_start_rx_ba_session_offl(v, sta->addr, 0);
	if (n == IEEE80211_STA_AUTHORIZED && (flags & F_FAILS))
		schedule_delayed_work(&s->fail, msecs_to_jiffies(3000));
	return (0);
}

static void
sim_vif(struct ieee80211_hw *hw, struct ieee80211_vif *v, u64 what)
{
	struct sim *s = hw->priv;

	if (what & BSS_CHANGED_ASSOC)
		s->associated = v->cfg.assoc;
}

static void
sim_link(struct ieee80211_hw *hw, struct ieee80211_vif *v, struct ieee80211_bss_conf *c, u64 what)
{
}

static int
sim_key(struct ieee80211_hw *hw, enum set_key_cmd cmd, struct ieee80211_vif *v, struct ieee80211_sta *sta, struct ieee80211_key_conf *k)
{
	struct sim *s = hw->priv;
	int i = k->keyidx + (k->flags & IEEE80211_KEY_FLAG_PAIRWISE ? 4 : 0);

	if (k->cipher != WLAN_CIPHER_SUITE_CCMP || k->keyidx > 3 || flags & F_NOKEYS)
		return (-EOPNOTSUPP);
	if (cmd == SET_KEY) {
		s->keys[i] = k;
		k->flags |= IEEE80211_KEY_FLAG_GENERATE_IV;
		k->hw_key_idx = i;
	} else {
		if (s->keys[i] != k)
			panic("wlsimlx: a key that is not there goes");
		s->keys[i] = NULL;
	}
	return (0);
}

static int
sim_ampdu(struct ieee80211_hw *hw, struct ieee80211_vif *v, struct ieee80211_ampdu_params *p)
{
	switch (p->action) {
	case IEEE80211_AMPDU_TX_START:
		return (IEEE80211_AMPDU_TX_START_IMMEDIATE);
	case IEEE80211_AMPDU_TX_STOP_CONT:
	case IEEE80211_AMPDU_TX_STOP_FLUSH:
	case IEEE80211_AMPDU_TX_STOP_FLUSH_CONT:
		ieee80211_stop_tx_ba_cb_irqsafe(v, p->sta->addr, p->tid);
		return (0);
	default:
		return (0);
	}
}

/* its own scan: a while on each channel, and with a connection back to the access point after each; what is to be sent waits then */
static void
sim_scan_work(struct work_struct *w)
{
	struct sim *s = container_of(w, struct sim, scan.work);
	struct cfg80211_scan_info info = { .aborted = false };

	if (s->req == NULL)
		return;
	if (s->away) {
		s->away = 0;
		sim_channel(s, s->home);
		ieee80211_wake_queues(s->hw);
		schedule_delayed_work(&s->scan, msecs_to_jiffies(100));
		return;
	}
	if (s->at >= s->req->n_channels) {
		s->req = NULL;
		ieee80211_scan_completed(s->hw, &info);
		return;
	}
	if (s->home != NULL) {
		ieee80211_stop_queues(s->hw);
		s->away = 1;
	}
	sim_channel(s, s->req->channels[s->at++]);
	schedule_delayed_work(&s->scan, msecs_to_jiffies(150));
}

static int
sim_hw_scan(struct ieee80211_hw *hw, struct ieee80211_vif *v, struct ieee80211_scan_request *r)
{
	struct sim *s = hw->priv;

	if (s->req != NULL)
		return (-EBUSY);
	s->req = &r->req;
	s->at = s->away = 0;
	s->home = s->associated ? s->now : NULL;
	schedule_delayed_work(&s->scan, 1);
	return (0);
}

static void
sim_cancel_scan(struct ieee80211_hw *hw, struct ieee80211_vif *v)
{
	struct sim *s = hw->priv;
	struct cfg80211_scan_info info = { .aborted = true };

	cancel_delayed_work_sync(&s->scan);
	if (s->away) {
		s->away = 0;
		sim_channel(s, s->home);
		ieee80211_wake_queues(hw);
	}
	if (s->req != NULL) {
		s->req = NULL;
		ieee80211_scan_completed(hw, &info);
	}
}

static int
sim_ctx_add(struct ieee80211_hw *hw, struct ieee80211_chanctx_conf *c)
{
	sim_channel(hw->priv, c->def.chan);
	return (0);
}

static void
sim_ctx_remove(struct ieee80211_hw *hw, struct ieee80211_chanctx_conf *c)
{
}

static void
sim_ctx_change(struct ieee80211_hw *hw, struct ieee80211_chanctx_conf *c, u32 what)
{
	if (what & IEEE80211_CHANCTX_CHANGE_CHANNEL)
		sim_channel(hw->priv, c->def.chan);
}

static int
sim_ctx_assign(struct ieee80211_hw *hw, struct ieee80211_vif *v, struct ieee80211_bss_conf *l, struct ieee80211_chanctx_conf *c)
{
	sim_channel(hw->priv, c->def.chan);
	return (0);
}

static void
sim_ctx_unassign(struct ieee80211_hw *hw, struct ieee80211_vif *v, struct ieee80211_bss_conf *l, struct ieee80211_chanctx_conf *c)
{
}

static struct ieee80211_ops sim_ops = {
	.tx = sim_tx,
	.wake_tx_queue = sim_wake,
	.start = sim_start,
	.stop = sim_stop,
	.config = sim_config,
	.add_interface = sim_add,
	.remove_interface = sim_remove,
	.configure_filter = sim_filter,
	.sta_state = sim_sta_state,
	.vif_cfg_changed = sim_vif,
	.link_info_changed = sim_link,
	.set_key = sim_key,
	.ampdu_action = sim_ampdu,
	.add_chanctx = ieee80211_emulate_add_chanctx,
	.remove_chanctx = ieee80211_emulate_remove_chanctx,
	.change_chanctx = ieee80211_emulate_change_chanctx,
	.switch_vif_chanctx = ieee80211_emulate_switch_vif_chanctx,
};

static struct ieee80211_rate rates[] = {
	{ .bitrate = 10, .hw_value = 0 }, { .bitrate = 20, .hw_value = 1 }, { .bitrate = 55, .hw_value = 2 }, { .bitrate = 110, .hw_value = 3 },
	{ .bitrate = 60, .hw_value = 4 }, { .bitrate = 90, .hw_value = 5 }, { .bitrate = 120, .hw_value = 6 }, { .bitrate = 180, .hw_value = 7 },
	{ .bitrate = 240, .hw_value = 8 }, { .bitrate = 360, .hw_value = 9 }, { .bitrate = 480, .hw_value = 10 }, { .bitrate = 540, .hw_value = 11 },
};
static struct linuxkpi_ieee80211_channel channels[13];
static struct ieee80211_supported_band band = {
	.band = NL80211_BAND_2GHZ, .channels = channels, .n_channels = 13, .bitrates = rates, .n_bitrates = 12,
	.ht_cap = { .ht_supported = true, .cap = IEEE80211_HT_CAP_SGI_20, .ampdu_factor = 3, .mcs = { .rx_mask = { 0xff }, .tx_params = IEEE80211_HT_MCS_TX_DEFINED } },
};

static void
sim_ready_work(struct work_struct *w)
{
	struct sim *s = container_of(w, struct sim, ready.work);
	int e = ieee80211_register_hw(s->hw);

	if (e != 0)
		printf("wlsimlx: not registered: %d\n", e);
}

static void
sim_table(struct ieee80211_hw *hw, struct ieee80211_vif *v, struct ieee80211_sta *sta)
{
	static int n;

	if (sta->rates->rate[0].idx < 0 || sta->rates->rate[0].count == 0)
		printf("wlsimlx: a table without a rate\n");
	if (n++ < 4)
		printf("wlsimlx: rates %d/%x %d/%x %d/%x %d/%x\n", sta->rates->rate[0].idx, sta->rates->rate[0].flags, sta->rates->rate[1].idx,
		    sta->rates->rate[1].flags, sta->rates->rate[2].idx, sta->rates->rate[2].flags, sta->rates->rate[3].idx, sta->rates->rate[3].flags);
}

static int
sim_init(void)
{
	static const u32 ciphers[] = { WLAN_CIPHER_SUITE_CCMP };
	struct ieee80211_hw *hw;
	uint8_t mac[6];
	struct sim *s;
	int i, e;

	if (!freetnu_wlsim_probe(mac))
		return (-ENODEV);
	flags = freetnu_option_num("wlansimflags");
	for (i = 0; i < 13; i++) {
		channels[i].band = NL80211_BAND_2GHZ;
		channels[i].center_freq = 2412 + 5 * i;
		channels[i].hw_value = i + 1;
		channels[i].max_power = 20;
	}
	if (flags & F_SCAN) {
		sim_ops.hw_scan = sim_hw_scan;
		sim_ops.cancel_hw_scan = sim_cancel_scan;
	}
	if (flags & F_CTX) {
		sim_ops.config = NULL;
		sim_ops.add_chanctx = sim_ctx_add;
		sim_ops.remove_chanctx = sim_ctx_remove;
		sim_ops.change_chanctx = sim_ctx_change;
		sim_ops.assign_vif_chanctx = sim_ctx_assign;
		sim_ops.unassign_vif_chanctx = sim_ctx_unassign;
		sim_ops.switch_vif_chanctx = NULL;
	}
	if (flags & F_TABLE)
		sim_ops.sta_rate_tbl_update = sim_table;
	if (flags & F_PLAIN)
		sim_ops.wake_tx_queue = ieee80211_handle_wake_tx_queue;
	hw = ieee80211_alloc_hw(sizeof(*s), &sim_ops);
	if (hw == NULL)
		return (-ENOMEM);
	s = hw->priv;
	s->hw = hw;
	the_sim = s;
	INIT_DELAYED_WORK(&s->rx, sim_rx_work);
	INIT_DELAYED_WORK(&s->scan, sim_scan_work);
	INIT_DELAYED_WORK(&s->fail, sim_fail_work);
	INIT_WORK(&s->tx, sim_tx_work);
	hw->queues = 4;
	hw->max_rates = 4;
	hw->max_rate_tries = 4;
	hw->wiphy->bands[NL80211_BAND_2GHZ] = &band;
	hw->wiphy->interface_modes = BIT(NL80211_IFTYPE_STATION);
	hw->wiphy->cipher_suites = ciphers;
	hw->wiphy->n_cipher_suites = 1;
	hw->wiphy->max_scan_ssids = 4;
	hw->wiphy->max_scan_ie_len = 2048;
	ieee80211_hw_set(hw, SIGNAL_DBM);
	ieee80211_hw_set(hw, AMPDU_AGGREGATION);
	ieee80211_hw_set(hw, MFP_CAPABLE);
	ieee80211_hw_set(hw, REPORTS_TX_ACK_STATUS);
	if (!(flags & F_NORATE))
		ieee80211_hw_set(hw, HAS_RATE_CONTROL);
	if (flags & F_TABLE)
		ieee80211_hw_set(hw, SUPPORTS_RC_TABLE);
	SET_IEEE80211_DEV(hw, &sim_dev);
	SET_IEEE80211_PERM_ADDR(hw, mac);
	if (flags & F_LATER) {
		INIT_DELAYED_WORK(&s->ready, sim_ready_work);
		schedule_delayed_work(&s->ready, 2 * HZ);
		return (0);
	}
	e = ieee80211_register_hw(hw);
	if (e != 0)
		ieee80211_free_hw(hw);
	return (e);
}
module_init(sim_init);
