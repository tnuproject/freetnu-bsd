/*
 * The interface of a card whose driver is Linux's, for OpenBSD's net80211:
 * scanning, joining, keys, block ack agreements, frames in both directions.
 * mac.c has the driver's side; bridge.h is all that passes between them.
 *
 * What takes time is done by one thread of the interface, one thing after the
 * other, so that nothing here happens twice at once.
 */
#include "bpfilter.h"

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/mbuf.h>
#include <sys/socket.h>
#include <sys/sockio.h>
#include <sys/device.h>
#include <sys/malloc.h>
#include <sys/proc.h>
#include <sys/rwlock.h>
#include <sys/task.h>
#include <sys/timeout.h>

#include <net/if.h>
#include <net/if_dl.h>
#include <net/if_media.h>
#if NBPFILTER > 0
#include <net/bpf.h>
#endif
#include <netinet/in.h>
#include <netinet/if_ether.h>

#include <net80211/ieee80211_var.h>
#include <net80211/ieee80211_amrr.h>

#include <freetnu.h>
#include "bridge.h"
#include "core.h"

int	ieee80211_can_use_ampdu(struct ieee80211com *, struct ieee80211_node *);

#define SCAN_LONG	25		/* seconds: the card has forgotten it */
#define SCAN_PAUSE	3		/* from one to the next that finds nothing */
#define BG_SELDOM	64		/* half seconds until the next look for a better access point, and twice that... */
#define SILENCE_ASK	3		/* seconds without the access point: it is asked */
#define SILENCE_GONE	8
#define DEAF_ASK	5		/* seconds that data went out and nothing came, with a card that */
#define DEAF_GONE	12		/* should tell by itself: its firmware may have stopped */
#define BA_AGAIN	10		/* seconds after an agreement was refused */

#define HAVE_PAIRWISE	1
#define HAVE_GROUP	2
#define HAVE_IGTK	4

void	 ieee80211_input_ba_gap_timeout(void *);

struct lxn {
	struct ieee80211com	 ic;		/* the first */
	struct lxm		*m;
	struct device		*dev;
	struct lx_caps		 caps;
	LIST_ENTRY(lxn)		 link;
	struct rwlock		 lock;		/* on, off, settings */
	u_int			 generation;
	struct taskq		*tq;
	int			 closing;	/* no new work */
	int			 going, slept, gone;
	struct proc		*inside;	/* the thread, when it is that which stops it */

	int			 (*newstate)(struct ieee80211com *, enum ieee80211_state, int);
	struct task		 state_task;
	enum ieee80211_state	 ns_state;
	int			 ns_arg;
	int			 joined;

	int			 scanning;		/* SCAN_BG: without leaving the access point */
	time_t			 scan_since;
	struct task		 scan_task, bg_task, roam_task;
	void			*roam;			/* where to: net80211's, with the last frame for the old one */
	size_t			 roam_size;
	struct timeout		 scan_later;

	struct task		 key_task;
	struct { struct ieee80211_node *ni; struct ieee80211_key *k; } keys[8];
	int			 nkeys, have;

	struct task		 ba_task;
	struct task		 prep_task;
	int			 auths;		/* frames to authenticate since the last join */
	uint16_t		 rx_on, rx_off;		/* by tid */
	uint16_t		 rx_offl;		/* agreed by the firmware: begins with the next frame */
	uint16_t		 tx_ask, tx_run, tx_off, tx_asked;
	time_t			 tx_not_before[8];

	struct task		 update_task, event_task, again_task, back_task;
	struct timeout		 back;
	int			 events;
	struct timeout		 watch;
	time_t			 heard;
	time_t			 unheard;	/* the first data that went out since */
};
#define N(ifp)	((struct lxn *)(ifp))		/* ic_if is the first of ic_ac, of ic, of this */

static LIST_HEAD(, lxn) all = LIST_HEAD_INITIALIZER(all);

static int	lxn_init(struct lxn *);
static void	lxn_stop(struct lxn *);

static void add(struct lxn *n, struct task *t) { if (!n->closing && !n->gone) task_add(n->tq, t); }

/* ---- the access point, for the driver ---- */

static void
bss(struct lxn *n, struct lx_bss *b, enum ieee80211_state to)
{
	struct ieee80211com *ic = &n->ic;
	struct ieee80211_node *ni = ic->ic_bss;
	static const uint8_t ac[4] = { EDCA_AC_BE, EDCA_AC_BK, EDCA_AC_VI, EDCA_AC_VO };
	struct ieee80211_channel *c = ni->ni_chan;
	int i, ht, vht, he, sco, mid, off, before = to != IEEE80211_S_RUN && !(ni->ni_flags & IEEE80211_NODE_HT);

	memset(b, 0, sizeof(*b));
	IEEE80211_ADDR_COPY(b->bssid, ni->ni_bssid);
	b->ssid_len = min(ni->ni_esslen, sizeof(b->ssid));
	memcpy(b->ssid, ni->ni_essid, b->ssid_len);
	b->freq = b->center = c->ic_freq;
	b->width = 20;
	b->interval = ni->ni_intval;
	b->capinfo = ni->ni_capinfo;
	b->aid = ni->ni_associd & 0x3fff;
	b->dtim = ni->ni_dtimperiod;
	memcpy(b->tsf, ni->ni_tstamp, 8);
	for (i = 0; i < ni->ni_rates.rs_nrates && b->nrates < nitems(b->rates); i++)
		b->rates[b->nrates++] = ni->ni_rates.rs_rates[i];
	b->qos = (ni->ni_flags & IEEE80211_NODE_QOS) != 0;
	b->short_slot = (ic->ic_flags & IEEE80211_F_SHSLOT) != 0;
	b->short_preamble = (ic->ic_flags & IEEE80211_F_SHPREAMBLE) != 0;
	b->protect = (ic->ic_flags & IEEE80211_F_USEPROT) != 0;
	b->rsn = (ic->ic_flags & IEEE80211_F_RSNON) != 0;
	b->mfp = (ni->ni_flags & IEEE80211_NODE_MFP) != 0;
	for (i = 0; i < 4; i++) {
		const struct ieee80211_edca_ac_params *p = &ic->ic_edca_ac[ac[i]];

		b->ac[i].cwmin = (1 << p->ac_ecwmin) - 1;
		b->ac[i].cwmax = (1 << p->ac_ecwmax) - 1;
		b->ac[i].aifs = p->ac_aifsn;
		b->ac[i].txop = p->ac_txoplimit;
		b->ac[i].acm = p->ac_acm;
	}

	/*
	 * Before the association only what the access point says of itself is
	 * known; the channel is taken as wide as it can become.
	 */
	ht = (ni->ni_flags & IEEE80211_NODE_HT) != 0;
	vht = (ni->ni_flags & IEEE80211_NODE_VHT) != 0;
	he = (ni->ni_flags & IEEE80211_NODE_HE) != 0;
	if (before) {
		ht = (ic->ic_flags & IEEE80211_F_HTON) && ieee80211_node_supports_ht(ni) &&
		    (c->ic_flags & IEEE80211_CHAN_HT);
		vht = ht && (ic->ic_flags & IEEE80211_F_VHTON) && ieee80211_node_supports_vht(ni) &&
		    (c->ic_flags & IEEE80211_CHAN_VHT);
	}
	if (!ht)
		return;
	b->ht = ni->ni_htcaps != 0 ? ni->ni_htcaps : IEEE80211_HTCAP_CBW20_40 << 8;
	memcpy(b->ht_mcs, ni->ni_rxmcs, sizeof(b->ht_mcs));
	b->ht_ampdu = ni->ni_ampdu_param;
	b->ht_tx = ni->ni_tx_mcs_set;
	b->ht_mode = ni->ni_htop1;
	if (vht) {
		b->has_vht = 1;
		b->vht = ni->ni_vhtcaps;
		b->vht_rx = ni->ni_vht_rxmcs;
		b->vht_tx = ni->ni_vht_txmcs;
	}
	if (he) {
		b->has_he = 1;
		memcpy(b->he_mac, ni->ni_he_mac_cap, sizeof(b->he_mac));
		memcpy(b->he_phy, ni->ni_he_phy_cap, sizeof(b->he_phy));
		memcpy(b->he_oper, ni->ni_he_oper_params, min(sizeof(b->he_oper), sizeof(ni->ni_he_oper_params)));
		b->he_rx80 = ni->ni_he_rxmcs_80;
		b->he_tx80 = ni->ni_he_txmcs_80;
		b->he_rx160 = ni->ni_he_rxmcs_160;
		b->he_tx160 = ni->ni_he_txmcs_160;
	}

	sco = ni->ni_htop0 & IEEE80211_HTOP0_SCO_MASK;
	if ((c->ic_flags & IEEE80211_CHAN_40MHZ) && ieee80211_node_supports_ht_chan40(ni) &&
	    (sco == IEEE80211_HTOP0_SCO_SCA || sco == IEEE80211_HTOP0_SCO_SCB)) {
		b->width = 40;
		b->center = b->freq + (sco == IEEE80211_HTOP0_SCO_SCA ? 10 : -10);
	}
	if (b->width == 40 && vht && (c->ic_xflags & IEEE80211_CHANX_80MHZ) && ieee80211_node_supports_vht_chan80(ni)) {
		/* (net80211 has worked out the middle of the whole channel) */
		mid = 5000 + 5 * ni->ni_vht_chan_center_freq_idx0;
		off = abs(mid - b->freq);
		if ((c->ic_xflags & IEEE80211_CHANX_160MHZ) && ieee80211_node_supports_vht_chan160(ni)) {
			if (off == 10 || off == 30 || off == 50 || off == 70) {
				b->width = 160;
				b->center = mid;
			}
		} else if (off == 10 || off == 30) {
			b->width = 80;
			b->center = mid;
		}
	}
}

/* ---- scanning ---- */

static uint8_t *
elements(struct ieee80211com *ic, uint8_t *p, int mode, int five)
{
	const struct ieee80211_rateset *rs = &ic->ic_sup_rates[mode];

	p = ieee80211_add_rates(p, rs);
	if (rs->rs_nrates > IEEE80211_RATE_SIZE)
		p = ieee80211_add_xrates(p, rs);
	if (ic->ic_flags & IEEE80211_F_HTON)
		p = ieee80211_add_htcaps(p, ic);
	if (five && (ic->ic_flags & IEEE80211_F_VHTON))
		p = ieee80211_add_vhtcaps(p, ic);
	if ((ic->ic_flags & IEEE80211_F_HEON) && (ic->ic_modecaps & (1 << IEEE80211_MODE_11AX)))
		p = ieee80211_add_hecaps(p, ic);
	return (p);
}

#define SCAN_BG		2

static int
scan(struct lxn *n, int bg)
{
	struct ieee80211com *ic = &n->ic;
	struct ifnet *ifp = &ic->ic_if;
	struct lx_scan *s;
	uint8_t *buf;
	int i, e;

	s = malloc(sizeof(*s), M_DEVBUF, M_WAITOK | M_ZERO);
	buf = malloc(1024, M_DEVBUF, M_WAITOK | M_ZERO);
	/* any name, and the one that is wanted: it may be hidden */
	s->ssid[s->nssids++] = NULL;
	if (ic->ic_des_esslen != 0) {
		s->ssid[s->nssids] = ic->ic_des_essid;
		s->ssid_len[s->nssids++] = ic->ic_des_esslen;
	}
	s->ies[0] = buf;
	s->ies_len[0] = elements(ic, buf, IEEE80211_MODE_11G, 0) - buf;
	s->ies[1] = buf + 512;
	s->ies_len[1] = elements(ic, buf + 512, IEEE80211_MODE_11A, 1) - (buf + 512);
	for (i = 1; i <= IEEE80211_CHAN_MAX && s->nfreqs < nitems(s->freqs); i++)
		if (ic->ic_channels[i].ic_flags != 0 && isset(ic->ic_chan_active, i))
			s->freqs[s->nfreqs++] = ic->ic_channels[i].ic_freq;
	e = lxm_scan(n->m, s);
	free(buf, M_DEVBUF, 1024);
	free(s, M_DEVBUF, sizeof(*s));
	if (e != 0) {
		if (e != ENXIO)
			printf("%s: cannot scan: error %d\n", ifp->if_xname, e);
		return (e);
	}

	n->scanning = bg ? SCAN_BG : 1;
	n->scan_since = getuptime();
	if (bg)
		return (0);
	if (IFM_MODE(ic->ic_media.ifm_cur->ifm_media) == IFM_AUTO)
		ieee80211_setmode(ic, IEEE80211_MODE_AUTO);
	ieee80211_set_link_state(ic, LINK_STATE_DOWN);
	ieee80211_node_cleanup(ic, ic->ic_bss);
	ic->ic_state = IEEE80211_S_SCAN;
	wakeup(&ic->ic_state);
	return (0);
}

void
lxn_scan_done(struct lxn *n)
{
	add(n, &n->scan_task);
}

static void
scan_done(void *a)
{
	struct lxn *n = a;
	struct ieee80211com *ic = &n->ic;
	int bg = n->scanning == SCAN_BG, s = splnet();

	if (!n->closing && n->scanning && (!bg || ic->ic_state == IEEE80211_S_RUN)) {
		n->scanning = 0;
		ieee80211_end_scan(&ic->ic_if);
		/* a card that has to leave the channel for it: not every few seconds */
		if (bg && !lxm_scans(n->m) && ic->ic_bgscan_fail > 0 && ic->ic_bgscan_fail < BG_SELDOM)
			ic->ic_bgscan_fail = BG_SELDOM;
	}
	splx(s);
}

/*
 * What else is there, while the connection goes on? net80211 asks when the
 * access point is weak, and `wifi scan`. It decides after that; when there is
 * a better one of the same network it says so with lxn_roam().
 */
static int
lxn_bgscan(struct ieee80211com *ic)
{
	struct lxn *n = (struct lxn *)ic;

	if (n->closing || n->gone || n->scanning || !n->joined || n->ns_state != IEEE80211_S_RUN)
		return (EBUSY);
	add(n, &n->bg_task);
	return (0);
}

static void
bg_run(void *a)
{
	struct lxn *n = a;
	struct ieee80211com *ic = &n->ic;
	int s = splnet();

	if (!n->closing && !n->scanning && ic->ic_state == IEEE80211_S_RUN && n->ns_state == IEEE80211_S_RUN &&
	    (ic->ic_flags & IEEE80211_F_BGSCAN) && scan(n, 1) != 0) {
		ic->ic_flags &= ~IEEE80211_F_BGSCAN;
		ic->ic_bgscan_fail = BG_SELDOM;
	}
	splx(s);
}

static void
lxn_roam(struct ieee80211com *ic, struct ieee80211_node_switch_bss_arg *arg, size_t size)
{
	struct lxn *n = (struct lxn *)ic;

	free(n->roam, M_DEVBUF, n->roam_size);
	n->roam = arg;
	n->roam_size = size;
	add(n, &n->roam_task);
}

static void
roam_run(void *a)
{
	struct lxn *n = a;
	struct ieee80211com *ic = &n->ic;
	struct ieee80211_node *ni = ic->ic_bss;
	int tid, s = splnet();

	if (n->closing || n->roam == NULL || ic->ic_state != IEEE80211_S_RUN || !(ic->ic_flags & IEEE80211_F_BGSCAN)) {
		free(n->roam, M_DEVBUF, n->roam_size);
		n->roam = NULL;
		splx(s);
		return;
	}
	/* no more data goes out (IEEE80211_F_TX_MGMT_ONLY); what waits goes first */
	for (tid = 0; tid < 8; tid++)
		if (n->tx_run & (1 << tid)) {
			lxm_ba_tx(n->m, tid, LXM_BA_STOP, NULL, 0);
			ieee80211_node_tx_ba_clear(ni, tid);
		}
	n->tx_run = n->tx_ask = n->tx_asked = 0;
	lxm_flush(n->m);
	if (!n->closing && ic->ic_state == IEEE80211_S_RUN && (ic->ic_flags & IEEE80211_F_BGSCAN)) {
		ni->ni_unref_arg = n->roam;
		ni->ni_unref_arg_size = n->roam_size;
		n->roam = NULL;
		ieee80211_node_tx_stopped(ic, ni);
	}
	splx(s);
}

static void scan_again(void *a) { add(a, &((struct lxn *)a)->state_task); }

/* ---- from one state to the other ---- */

/*
 * The connection is open for data. net80211 sends frames with a priority,
 * the only ones that go in blocks, once there is an agreement; firmware that
 * makes them by itself does so when it sees such frames.
 */
static void
open_for_data(struct lxn *n)
{
	struct ieee80211com *ic = &n->ic;
	struct ieee80211_node *ni = ic->ic_bss;
	int tid;

	lxm_authorized(n->m);
	if (n->closing || ic->ic_state != IEEE80211_S_RUN || !n->caps.own_ba || !ieee80211_can_use_ampdu(ic, ni))
		return;
	for (tid = 0; tid < 8; tid++)
		ieee80211_addba_request(ic, ni, ni->ni_qos_txseqs[tid], tid);
}

static void
prep_run(void *a)
{
	struct lxn *n = a;

	if (!n->closing && n->joined && n->ic.ic_state == IEEE80211_S_AUTH)
		lxm_prepare(n->m, 0);
}

static void
state_run(void *a)
{
	struct lxn *n = a;
	struct ieee80211com *ic = &n->ic;
	struct ifnet *ifp = &ic->ic_if;
	enum ieee80211_state to = n->ns_state, from = ic->ic_state;
	struct lx_bss b;
	int e = 0, arg = n->ns_arg, s = splnet();
	time_t since;

	if (n->closing)
		goto out;
	if (from == IEEE80211_S_SCAN && to == from) {
		if (n->scanning)
			goto out;
		/* nothing was found: not without a pause */
		since = getuptime() - n->scan_since;
		if (n->scan_since != 0 && since < SCAN_PAUSE) {
			timeout_add_sec(&n->scan_later, SCAN_PAUSE - since);
			goto out;
		}
	}
	if (n->scanning) {
		lxm_scan_stop(n->m);
		n->scanning = 0;
		ic->ic_flags &= ~IEEE80211_F_BGSCAN;
	}
	if (to <= IEEE80211_S_AUTH && n->joined) {
		if (from == IEEE80211_S_RUN && to == IEEE80211_S_AUTH)
			lxm_flush(n->m);	/* (the old one is told) */
		lxm_leave(n->m);
		n->joined = 0;
		n->have = 0;
	}
	if (n->closing)
		goto out;
	switch (to) {
	case IEEE80211_S_SCAN:
		e = scan(n, 0);
		if (e == 0)
			goto out;
		break;
	case IEEE80211_S_AUTH:
		bss(n, &b, to);
		n->joined = 1;
		n->have = 0;
		n->rx_on = n->rx_off = n->rx_offl = n->tx_ask = n->tx_run = n->tx_off = n->tx_asked = 0;
		memset(n->tx_not_before, 0, sizeof(n->tx_not_before));
		n->heard = getuptime(), n->unheard = 0;
		n->auths = 0;
		e = lxm_join(n->m, &b);
		break;
	case IEEE80211_S_ASSOC:
		lxm_prepare(n->m, 1);
		break;
	case IEEE80211_S_RUN:
		bss(n, &b, to);
		e = lxm_assoc(n->m, &b);
		n->heard = getuptime(), n->unheard = 0;
		break;
	default:
		break;
	}
	if (n->closing)
		goto out;
	if (n->ns_state != to && to != IEEE80211_S_INIT)
		goto out;		/* it has been decided otherwise meanwhile */
	if (e != 0) {
		if (ifp->if_flags & IFF_DEBUG)
			printf("%s: state %d: error %d\n", ifp->if_xname, to, e);
		timeout_add_sec(&n->scan_later, SCAN_PAUSE);
		n->ns_state = IEEE80211_S_SCAN;
		n->ns_arg = -1;
		if (ic->ic_state > IEEE80211_S_SCAN)
			ic->ic_state = IEEE80211_S_SCAN;
		n->scan_since = 0;
		goto out;
	}
	(*n->newstate)(ic, to, arg);
	if (to == IEEE80211_S_RUN && !(ic->ic_flags & IEEE80211_F_RSNON))
		open_for_data(n);
	if_start(ifp);
out:
	splx(s);
}

static int
lxn_newstate(struct ieee80211com *ic, enum ieee80211_state to, int arg)
{
	struct lxn *n = (struct lxn *)ic;

	/* scanning again and again and, from an access point to another, AUTH */
	if (n->ns_state == to && to != IEEE80211_S_SCAN && to != IEEE80211_S_AUTH)
		return (0);
	timeout_del(&n->scan_later);
	if (ic->ic_state == IEEE80211_S_RUN) {
		task_del(n->tq, &n->ba_task);
		task_del(n->tq, &n->key_task);
		task_del(n->tq, &n->update_task);
		n->nkeys = 0;
	}
	n->ns_state = to;
	n->ns_arg = arg;
	add(n, &n->state_task);
	return (0);
}

/* ---- keys ---- */

static int
by_card(const struct ieee80211_key *k)
{
	return (k->k_cipher == IEEE80211_CIPHER_CCMP && !(k->k_flags & IEEE80211_KEY_IGTK));
}

/*
 * Each key is known here too: management frames are encrypted here, and what
 * the card has not decrypted is.
 */
static int
lxn_set_key(struct ieee80211com *ic, struct ieee80211_node *ni, struct ieee80211_key *k)
{
	struct lxn *n = (struct lxn *)ic;
	int e = ieee80211_set_key(ic, ni, k);

	if (e != 0)
		return (e);
	if (ni == NULL)
		return (0);		/* WEP */
	if (n->nkeys >= nitems(n->keys))
		return (ENOSPC);
	n->keys[n->nkeys].ni = ni;
	n->keys[n->nkeys++].k = k;
	add(n, &n->key_task);
	return (EBUSY);
}

static void
keys_run(void *a)
{
	struct lxn *n = a;
	struct ieee80211com *ic = &n->ic;
	struct ieee80211_node *ni = ic->ic_bss;
	struct ieee80211_key *k;
	int want = HAVE_PAIRWISE | HAVE_GROUP, pair, e, i, s = splnet();

	while (n->nkeys > 0 && !n->closing) {
		if (n->keys[0].ni != ni) {
			n->nkeys = 0;
			break;
		}
		k = n->keys[0].k;
		n->nkeys--;
		for (i = 0; i < n->nkeys; i++)
			n->keys[i] = n->keys[i + 1];
		pair = !(k->k_flags & (IEEE80211_KEY_GROUP | IEEE80211_KEY_IGTK));
		if (by_card(k)) {
			e = lxm_key(n->m, pair, k->k_id, k->k_key, k->k_len, k->k_tsc, k->k_rsc);
			if (e != 0 && (ic->ic_if.if_flags & IFF_DEBUG))
				printf("%s: key %d is not for the card (%d)\n", ic->ic_if.if_xname, k->k_id, e);
		} else if (!(k->k_flags & IEEE80211_KEY_IGTK))
			lxm_key_gone(n->m, pair, k->k_id);
		if (k->k_flags & IEEE80211_KEY_IGTK) {
			n->have |= HAVE_IGTK;
			ic->ic_igtk_kid = k->k_id;
		} else if (k->k_flags & IEEE80211_KEY_GROUP) {
			n->have |= HAVE_GROUP;
			ic->ic_def_txkey = k->k_id;
		} else
			n->have |= HAVE_PAIRWISE;
	}
	if (ni->ni_flags & IEEE80211_NODE_MFP)
		want |= HAVE_IGTK;
	if (!n->closing && ic->ic_state == IEEE80211_S_RUN && (n->have & want) == want) {
		if (ni->ni_flags & IEEE80211_NODE_MFP)
			ni->ni_flags |= IEEE80211_NODE_TXMGMTPROT;
		open_for_data(n);
		ni->ni_port_valid = 1;
		ieee80211_set_link_state(ic, LINK_STATE_UP);
		ni->ni_assoc_fail = 0;
		if_start(&ic->ic_if);
	}
	splx(s);
}

/* ---- block ack ---- */

static int
lxn_rx_ba(struct ieee80211com *ic, struct ieee80211_node *ni, uint8_t tid)
{
	struct lxn *n = (struct lxn *)ic;

	if (!n->caps.ampdu || tid >= 8)
		return (ENOTSUP);
	n->rx_on |= 1 << tid;
	n->rx_off &= ~(1 << tid);
	add(n, &n->ba_task);
	return (EBUSY);
}

static void
lxn_rx_ba_stop(struct ieee80211com *ic, struct ieee80211_node *ni, uint8_t tid)
{
	struct lxn *n = (struct lxn *)ic;

	if (tid >= 8 || !n->caps.ampdu)
		return;
	n->rx_off |= 1 << tid;
	n->rx_on &= ~(1 << tid);
	add(n, &n->ba_task);
}

/*
 * Some firmware answers the access point by itself and only tells. The frames
 * come as they were received, so they are put in order here all the same.
 */
static void
offl_end(struct ieee80211_rx_ba *ba)
{
	int i;

	ba->ba_state = IEEE80211_BA_INIT;
	timeout_del(&ba->ba_to);
	timeout_del(&ba->ba_gap_to);
	ba->ba_gapwait = 0;
	if (ba->ba_buf == NULL)
		return;
	for (i = 0; i < IEEE80211_BA_MAX_WINSZ; i++)
		m_freem(ba->ba_buf[i].m);
	free(ba->ba_buf, M_DEVBUF, IEEE80211_BA_MAX_WINSZ * sizeof(*ba->ba_buf));
	ba->ba_buf = NULL;
}

void
lxn_ba_offl(struct lxn *n, int tid, int on)
{
	int s = splnet();

	n->rx_offl &= ~(1 << tid);
	if (tid < 8 && n->ic.ic_state == IEEE80211_S_RUN) {
		if (n->ic.ic_bss->ni_rx_ba[tid].ba_state != IEEE80211_BA_INIT)
			offl_end(&n->ic.ic_bss->ni_rx_ba[tid]);
		if (on)
			n->rx_offl |= 1 << tid;
	}
	splx(s);
}

static void
offl_begin(struct lxn *n, struct ieee80211_node *ni, const struct ieee80211_frame *wh)
{
	int tid = ieee80211_get_qos(wh) & IEEE80211_QOS_TID;
	struct ieee80211_rx_ba *ba = &ni->ni_rx_ba[tid];

	if (tid >= 8 || !(n->rx_offl & (1 << tid)) || ni != n->ic.ic_bss || IEEE80211_IS_MULTICAST(wh->i_addr1))
		return;
	n->rx_offl &= ~(1 << tid);
	if (ba->ba_state != IEEE80211_BA_INIT)
		return;
	ba->ba_buf = malloc(IEEE80211_BA_MAX_WINSZ * sizeof(*ba->ba_buf), M_DEVBUF, M_NOWAIT | M_ZERO);
	if (ba->ba_buf == NULL)
		return;
	ba->ba_ni = ni;
	ba->ba_timeout_val = 0;
	timeout_set(&ba->ba_to, ieee80211_rx_ba_timeout, ba);
	timeout_set(&ba->ba_gap_to, ieee80211_input_ba_gap_timeout, ba);
	ba->ba_gapwait = 0;
	ba->ba_winsize = IEEE80211_BA_MAX_WINSZ;
	ba->ba_params = 0;
	ba->ba_winstart = letoh16(*(const uint16_t *)wh->i_seq) >> IEEE80211_SEQ_SEQ_SHIFT;
	ba->ba_winend = (ba->ba_winstart + ba->ba_winsize - 1) & 0xfff;
	ba->ba_head = 0;
	ba->ba_state = IEEE80211_BA_AGREED;
}

/* The access point has agreed. */
static int
lxn_tx_ba(struct ieee80211com *ic, struct ieee80211_node *ni, uint8_t tid)
{
	struct lxn *n = (struct lxn *)ic;

	if (n->caps.own_ba)
		return (0);
	if (tid >= 8 || !(n->tx_asked & (1 << tid)))
		return (ENOTSUP);
	n->tx_run |= 1 << tid;
	add(n, &n->ba_task);
	return (EBUSY);
}

static void
lxn_tx_ba_stop(struct ieee80211com *ic, struct ieee80211_node *ni, uint8_t tid)
{
	struct lxn *n = (struct lxn *)ic;

	if (tid >= 8 || n->caps.own_ba)
		return;
	n->tx_off |= 1 << tid;
	n->tx_run &= ~(1 << tid);
	add(n, &n->ba_task);
}

void
lxn_ba_wanted(struct lxn *n, int tid)
{
	if (tid >= 8 || !n->caps.ampdu || n->caps.own_ba || n->ic.ic_state != IEEE80211_S_RUN ||
	    ((n->tx_ask | n->tx_asked) & (1 << tid)) || getuptime() < n->tx_not_before[tid] ||
	    !(n->ic.ic_bss->ni_flags & IEEE80211_NODE_HT) || (n->have & HAVE_PAIRWISE) == 0 && (n->ic.ic_flags & IEEE80211_F_RSNON))
		return;
	n->tx_ask |= 1 << tid;
	add(n, &n->ba_task);
}

void
lxn_ba_unwanted(struct lxn *n, int tid)
{
	if (tid < 8 && n->ic.ic_state == IEEE80211_S_RUN && n->ic.ic_bss->ni_tx_ba[tid].ba_state != IEEE80211_BA_INIT)
		ieee80211_delba_request(&n->ic, n->ic.ic_bss, IEEE80211_REASON_AUTH_LEAVE, 1, tid);
}

static void
ba_run(void *a)
{
	struct lxn *n = a;
	struct ieee80211com *ic = &n->ic;
	struct ieee80211_node *ni = ic->ic_bss;
	int tid, bit, e, window, s = splnet();
	uint16_t ssn;

	for (tid = 0; tid < 8 && !n->closing && ic->ic_state == IEEE80211_S_RUN; tid++) {
		bit = 1 << tid;
		if (n->rx_off & bit) {
			n->rx_off &= ~bit;
			lxm_ba_rx(n->m, tid, 0, 0, NULL);
		}
		if (n->rx_on & bit) {
			struct ieee80211_rx_ba *ba = &ni->ni_rx_ba[tid];

			n->rx_on &= ~bit;
			window = ba->ba_winsize;
			e = lxm_ba_rx(n->m, tid, 1, ba->ba_winstart, &window);
			if (n->closing || ic->ic_state != IEEE80211_S_RUN)
				break;
			if (e == 0)
				ieee80211_addba_req_accept(ic, ni, tid);
			else
				ieee80211_addba_req_refuse(ic, ni, tid);
		}
		if (n->tx_off & bit) {
			n->tx_off &= ~bit;
			n->tx_asked &= ~bit;
			n->tx_not_before[tid] = getuptime() + BA_AGAIN;
			lxm_ba_tx(n->m, tid, LXM_BA_STOP, NULL, 0);
		}
		if (n->tx_ask & bit) {
			n->tx_ask &= ~bit;
			ssn = ni->ni_qos_txseqs[tid];
			if (ni->ni_tx_ba[tid].ba_state != IEEE80211_BA_INIT)
				continue;
			e = lxm_ba_tx(n->m, tid, LXM_BA_START, &ssn, 0);
			if (n->closing || ic->ic_state != IEEE80211_S_RUN)
				break;
			if (e == 0) {
				n->tx_asked |= bit;
				e = ieee80211_addba_request(ic, ni, ssn, tid);
				if_start(&ic->ic_if);
			}
			if (e != 0) {
				n->tx_asked &= ~bit;
				n->tx_not_before[tid] = getuptime() + BA_AGAIN;
				lxm_ba_tx(n->m, tid, LXM_BA_STOP, NULL, 0);
			}
		}
		if (n->tx_run & bit) {
			struct ieee80211_tx_ba *ba = &ni->ni_tx_ba[tid];
			uint16_t next = ni->ni_qos_txseqs[tid];

			n->tx_run &= ~bit;
			e = lxm_ba_tx(n->m, tid, LXM_BA_RUN, NULL, ba->ba_winsize);
			if (n->closing || ic->ic_state != IEEE80211_S_RUN)
				break;
			if (e == 0) {
				/* (it goes back to the first of them, but the frames that wait have theirs) */
				next = ni->ni_qos_txseqs[tid];
				ieee80211_addba_resp_accept(ic, ni, tid);
				ni->ni_qos_txseqs[tid] = next;
			} else {
				ieee80211_addba_resp_refuse(ic, ni, tid, IEEE80211_STATUS_UNSPECIFIED);
				n->tx_asked &= ~bit;
				n->tx_not_before[tid] = getuptime() + BA_AGAIN;
				lxm_ba_tx(n->m, tid, LXM_BA_STOP, NULL, 0);
			}
		}
	}
	splx(s);
}

/* ---- what changes while it runs ---- */

static void
update_run(void *a)
{
	struct lxn *n = a;
	struct lx_bss b;
	int s = splnet();

	if (!n->closing && n->ic.ic_state == IEEE80211_S_RUN && n->joined) {
		bss(n, &b, IEEE80211_S_RUN);
		lxm_update(n->m, &b);
	}
	splx(s);
}

static void
lxn_update(struct ieee80211com *ic)
{
	struct lxn *n = (struct lxn *)ic;

	if (ic->ic_state == IEEE80211_S_RUN)
		add(n, &n->update_task);
}

void
lxn_event(struct lxn *n, int what)
{
	n->events |= 1 << what;
	add(n, &n->event_task);
}

/*
 * The access point is there: it has acknowledged what was sent. It need not
 * have anything to say (nobody answers what goes out on a quiet network), and
 * a question that waits for its answer has got one. Where the beacons are
 * counted (n->heard) this changes nothing: some cards only make it up.
 */
void
lxn_answered(struct lxn *n)
{
	if (n->ic.ic_state != IEEE80211_S_RUN)
		return;
	n->unheard = 0;
	n->ic.ic_mgt_timer = 0;
}

static void
event_run(void *a)
{
	struct lxn *n = a;
	struct ieee80211com *ic = &n->ic;
	int what = n->events, s = splnet();

	n->events = 0;
	if (n->closing) {
		splx(s);
		return;
	}
	if (what & (1 << LXN_AGAIN | 1 << LXN_GONE)) {
		if (ic->ic_state > IEEE80211_S_SCAN) {
			if (ic->ic_if.if_flags & IFF_DEBUG)
				printf("%s: the connection is lost\n", ic->ic_if.if_xname);
			ieee80211_new_state(ic, IEEE80211_S_SCAN, -1);
		} else if (ic->ic_state == IEEE80211_S_SCAN && !n->scanning)
			add(n, &n->state_task);
	} else if ((what & (1 << LXN_BEACONS)) && ic->ic_state == IEEE80211_S_RUN && ic->ic_mgt_timer == 0)
		IEEE80211_SEND_MGMT(ic, ic->ic_bss, IEEE80211_FC0_SUBTYPE_PROBE_REQ, 0);
	splx(s);
}

static void
watch(void *a)
{
	struct lxn *n = a;
	struct ieee80211com *ic = &n->ic;
	struct ifnet *ifp = &ic->ic_if;
	int tid, quiet, s = splnet();

	if (!(ifp->if_flags & IFF_RUNNING) || n->closing) {
		splx(s);
		return;
	}
	ieee80211_watchdog(ifp);
	if (n->scanning && getuptime() - n->scan_since > SCAN_LONG) {
		printf("%s: a scan did not come to its end\n", ifp->if_xname);
		n->scan_since = 0;
		add(n, &n->again_task);
	}
	ic->ic_mbps = ic->ic_state == IEEE80211_S_RUN ? lxm_rate(n->m) : 0;
	if (ic->ic_mbps > 0)
		ifp->if_baudrate = IF_Mbps(ic->ic_mbps);
	if (ic->ic_state == IEEE80211_S_RUN) {
		quiet = getuptime() - n->heard;
		if (!lxm_watches(n->m) && quiet >= SILENCE_GONE)
			lxn_event(n, LXN_GONE);
		else if (!lxm_watches(n->m) && quiet >= SILENCE_ASK)
			lxn_event(n, LXN_BEACONS);
		quiet = n->unheard != 0 ? getuptime() - n->unheard : 0;
		if (lxm_watches(n->m) && quiet >= DEAF_GONE)
			lxn_event(n, LXN_GONE);
		else if (lxm_watches(n->m) && quiet >= DEAF_ASK)
			lxn_event(n, LXN_BEACONS);
		/* an agreement that was not answered, or refused */
		for (tid = 0; tid < 8; tid++)
			if ((n->tx_asked & (1 << tid)) && !(n->tx_run & (1 << tid)) &&
			    ic->ic_bss->ni_tx_ba[tid].ba_state == IEEE80211_BA_INIT) {
				n->tx_off |= 1 << tid;
				add(n, &n->ba_task);
			}
	}
	timeout_add_msec(&n->watch, 1000);
	splx(s);
}

/* ---- frames ---- */

static int
send(struct lxn *n, struct mbuf *m, struct ieee80211_node *ni, int flags)
{
	struct ieee80211com *ic = &n->ic;
	struct ieee80211_frame *wh = mtod(m, struct ieee80211_frame *);
	struct ieee80211_key *k;
	struct lx_out o;
	int mgmt = (wh->i_fc[0] & IEEE80211_FC0_TYPE_MASK) == IEEE80211_FC0_TYPE_MGT, id = 0, pair, len;

	if (wh->i_fc[1] & IEEE80211_FC1_PROTECTED) {
		k = ieee80211_get_txkey(ic, wh, ni);
		pair = !(k->k_flags & (IEEE80211_KEY_GROUP | IEEE80211_KEY_IGTK));
		id = k->k_id;
		if (!mgmt && by_card(k) && lxm_has_key(n->m, pair, id))
			flags |= LXM_TX_HWKEY | (pair ? LXM_TX_PAIRWISE : 0);
		else {
			int shared = by_card(k) && lxm_has_key(n->m, pair, id);

			if (shared)
				k->k_tsc = lxm_pn(n->m, pair, id, k->k_tsc);
			m = ieee80211_encrypt(ic, m, k);
			if (m == NULL)
				return (ENOBUFS);
			if (shared)
				lxm_pn(n->m, pair, id, k->k_tsc);
		}
	}
	len = m->m_pkthdr.len;
	if (lxm_buffer(n->m, len, &o) != 0) {
		m_freem(m);
		return (ENOBUFS);
	}
	m_copydata(m, 0, len, o.data);
	m_freem(m);
	lxm_tx(n->m, &o, flags, id);
	return (0);
}

static void
lxn_start(struct ifnet *ifp)
{
	struct lxn *n = N(ifp);
	struct ieee80211com *ic = &n->ic;
	struct ieee80211_node *ni;
	struct ether_header *eh;
	struct mbuf *m;
	int flags, probe;

	if (!(ifp->if_flags & IFF_RUNNING) || n->going)
		return;
	n->going = 1;
	for (;;) {
		flags = 0;
		m = mq_dequeue(&ic->ic_mgtq);
		if (m != NULL) {
			ni = m->m_pkthdr.ph_cookie;
			probe = (mtod(m, struct ieee80211_frame *)->i_fc[0] & IEEE80211_FC0_SUBTYPE_MASK) == IEEE80211_FC0_SUBTYPE_PROBE_REQ;
			if (!n->joined && !probe) {
				/* there is nobody any more that it could be for */
				m_freem(m);
				ieee80211_release_node(ic, ni);
				continue;
			}
			/* WPA3 asks twice, and may have to ask again: each time the card has to stay a while longer */
			if (ic->ic_state == IEEE80211_S_AUTH &&
			    (mtod(m, struct ieee80211_frame *)->i_fc[0] & IEEE80211_FC0_SUBTYPE_MASK) == IEEE80211_FC0_SUBTYPE_AUTH && n->auths++ > 0)
				add(n, &n->prep_task);
		} else {
			if (ic->ic_state != IEEE80211_S_RUN || (ic->ic_xflags & IEEE80211_F_TX_MGMT_ONLY) || ifq_is_oactive(&ifp->if_snd))
				break;
			if (!lxm_room(n->m)) {
				ifq_set_oactive(&ifp->if_snd);
				break;
			}
			m = ifq_dequeue(&ifp->if_snd);
			if (m == NULL)
				break;
			if (m->m_len < sizeof(*eh) && (m = m_pullup(m, sizeof(*eh))) == NULL) {
				ifp->if_oerrors++;
				continue;
			}
			eh = mtod(m, struct ether_header *);
			if (eh->ether_type == htons(ETHERTYPE_EAPOL))
				flags |= LXM_TX_EAPOL;
#if NBPFILTER > 0
			if (ifp->if_bpf != NULL)
				bpf_mtap(ifp->if_bpf, m, BPF_DIRECTION_OUT);
#endif
			if ((m = ieee80211_encap(ifp, m, &ni)) == NULL) {
				ifp->if_oerrors++;
				continue;
			}
			if (n->unheard == 0)
				n->unheard = getuptime();
		}
#if NBPFILTER > 0
		if (ic->ic_rawbpf != NULL)
			bpf_mtap(ic->ic_rawbpf, m, BPF_DIRECTION_OUT);
#endif
		if (send(n, m, ni, flags) != 0)
			ifp->if_oerrors++;
		else
			ifp->if_opackets++;
		ieee80211_release_node(ic, ni);
	}
	n->going = 0;
}

void
lxn_room(struct lxn *n)
{
	struct ifnet *ifp = &n->ic.ic_if;

	if (ifq_is_oactive(&ifp->if_snd))
		ifq_restart(&ifp->if_snd);
}

void *
lxn_rx_buffer(size_t len, uint8_t **data)
{
	struct mbuf *m;

	MGETHDR(m, M_DONTWAIT, MT_DATA);
	if (m == NULL)
		return (NULL);
	if (len > MHLEN) {
		MCLGETL(m, M_DONTWAIT, max(len, MCLBYTES));
		if (!(m->m_flags & M_EXT)) {
			m_freem(m);
			return (NULL);
		}
	}
	m->m_len = m->m_pkthdr.len = len;
	*data = mtod(m, uint8_t *);
	return (m);
}

/* A number that has been seen already is refused; the rest is net80211's. */
static int
replayed(struct lxn *n, struct mbuf *m, struct ieee80211_node *ni, const struct lx_rx *r)
{
	struct ieee80211com *ic = &n->ic;
	struct ieee80211_frame *wh = mtod(m, struct ieee80211_frame *);
	int hl = ieee80211_get_hdrlen(wh), tid;
	struct ieee80211_key *k;
	uint8_t *iv = (uint8_t *)wh + hl;
	uint64_t pn;

	if (m->m_len < hl + 8 || !(iv[3] & IEEE80211_WEP_EXTIV))
		return (1);
	k = ieee80211_get_rxkey(ic, m, ni);
	if (k == NULL || k->k_cipher != IEEE80211_CIPHER_CCMP)
		return (1);
	if ((wh->i_fc[0] & IEEE80211_FC0_TYPE_MASK) == IEEE80211_FC0_TYPE_MGT)
		return (0);		/* (they have a count of their own there) */
	tid = ieee80211_has_qos(wh) ? ieee80211_get_qos(wh) & IEEE80211_QOS_TID : 0;
	pn = (uint64_t)iv[0] | (uint64_t)iv[1] << 8 | (uint64_t)iv[4] << 16 | (uint64_t)iv[5] << 24 |
	    (uint64_t)iv[6] << 32 | (uint64_t)iv[7] << 40;
	if (r->same_pn ? pn < k->k_rsc[tid] : pn <= k->k_rsc[tid]) {
		ic->ic_stats.is_ccmp_replays++;
		return (1);
	}
	return (0);
}

void
lxn_rx(struct lxn *n, void *b, const struct lx_rx *r)
{
	struct ieee80211com *ic = &n->ic;
	struct ifnet *ifp = &ic->ic_if;
	struct mbuf_list ml = MBUF_LIST_INITIALIZER();
	struct mbuf *m = b;
	struct ieee80211_frame *wh;
	struct ieee80211_rxinfo rxi;
	struct ieee80211_node *ni;
	int s = splnet();

	if (!(ifp->if_flags & IFF_RUNNING) || n->closing || m->m_len < sizeof(struct ieee80211_frame)) {
		m_freem(m);
		splx(s);
		return;
	}
	wh = mtod(m, struct ieee80211_frame *);
	memset(&rxi, 0, sizeof(rxi));
	rxi.rxi_rssi = (uint8_t)(int8_t)max(-120, min(-1, r->dbm));
	rxi.rxi_tstamp = r->stamp;
	rxi.rxi_chan = r->chan;
	ni = ieee80211_find_rxnode(ic, wh);
	if (ic->ic_state == IEEE80211_S_RUN && IEEE80211_ADDR_EQ(wh->i_addr2, ic->ic_bss->ni_bssid))
		n->heard = getuptime(), n->unheard = 0;
	if (r->decrypted) {
		rxi.rxi_flags |= IEEE80211_RXI_HWDEC;
		if (r->same_pn)
			rxi.rxi_flags |= IEEE80211_RXI_HWDEC_SAME_PN;
		if ((wh->i_fc[1] & IEEE80211_FC1_PROTECTED) && replayed(n, m, ni, r)) {
			ifp->if_ierrors++;
			m_freem(m);
			ieee80211_release_node(ic, ni);
			splx(s);
			return;
		}
	}
	if (r->ordered)
		rxi.rxi_flags |= IEEE80211_RXI_AMPDU_DONE;
	if (n->rx_offl != 0 && ieee80211_has_qos(wh))
		offl_begin(n, ni, wh);
#if NBPFILTER > 0
	if (ic->ic_rawbpf != NULL)
		bpf_mtap(ic->ic_rawbpf, m, BPF_DIRECTION_IN);
#endif
	ieee80211_inputm(ifp, m, ni, &rxi, &ml);
	ieee80211_release_node(ic, ni);
	if_input(ifp, &ml);
	splx(s);
}

/* ---- on, off, settings ---- */

static int
lxn_init(struct lxn *n)
{
	struct ifnet *ifp = &n->ic.ic_if;
	int e;

	if (n->gone || n->slept)
		return (ENXIO);
	n->closing = 0;
	/* (somebody may have given it another than that of the card) */
	if (ETHER_IS_ANYADDR(((struct arpcom *)ifp)->ac_enaddr))
		(void)if_setlladdr(ifp, n->caps.addr);
	IEEE80211_ADDR_COPY(n->ic.ic_myaddr, ((struct arpcom *)ifp)->ac_enaddr);
	lxm_address(n->m, n->ic.ic_myaddr);
	n->nkeys = n->events = 0;
	e = lxm_start(n->m);
	if (e != 0)
		return (e);
	n->scanning = n->joined = n->have = n->nkeys = n->events = 0;
	n->scan_since = 0;
	n->ns_state = IEEE80211_S_INIT;
	ifq_clr_oactive(&ifp->if_snd);
	ifp->if_flags |= IFF_RUNNING;
	timeout_add_msec(&n->watch, 1000);
	ieee80211_begin_scan(ifp);
	return (0);
}

static void
lxn_stop(struct lxn *n)
{
	struct ieee80211com *ic = &n->ic;
	struct ifnet *ifp = &ic->ic_if;
	int s;

	if (!(ifp->if_flags & IFF_RUNNING))
		return;
	s = splnet();
	/* it is told that we go */
	if (ic->ic_state == IEEE80211_S_RUN && !n->gone && !n->closing) {
		IEEE80211_SEND_MGMT(ic, ic->ic_bss, IEEE80211_FC0_SUBTYPE_DEAUTH, IEEE80211_REASON_AUTH_LEAVE);
		tsleep_nsec(&n->closing, 0, "wlbye", MSEC_TO_NSEC(30));
	}
	n->closing = 1;
	timeout_del(&n->watch);
	timeout_del(&n->scan_later);
	task_del(n->tq, &n->state_task);
	task_del(n->tq, &n->scan_task);
	task_del(n->tq, &n->bg_task);
	task_del(n->tq, &n->roam_task);
	task_del(n->tq, &n->key_task);
	task_del(n->tq, &n->ba_task);
	task_del(n->tq, &n->prep_task);
	task_del(n->tq, &n->update_task);
	task_del(n->tq, &n->event_task);
	splx(s);
	/* one that has begun comes to its end */
	if (n->inside != curproc)
		taskq_barrier(n->tq);
	s = splnet();
	ifp->if_flags &= ~IFF_RUNNING;
	ifq_clr_oactive(&ifp->if_snd);
	(*n->newstate)(ic, IEEE80211_S_INIT, -1);
	n->ns_state = IEEE80211_S_INIT;
	splx(s);
	n->joined = n->scanning = 0;
	ic->ic_flags &= ~IEEE80211_F_BGSCAN;
	free(n->roam, M_DEVBUF, n->roam_size);
	n->roam = NULL;
	n->nkeys = 0;
	lxm_stop(n->m);
}

/* Off and on again: it is stuck. */
static void
again_run(void *a)
{
	struct lxn *n = a;
	struct ifnet *ifp = &n->ic.ic_if;

	if (n->closing || rw_enter(&n->lock, RW_WRITE | RW_NOSLEEP) != 0)
		return;		/* somebody does just that */
	n->inside = curproc;
	if ((ifp->if_flags & (IFF_UP | IFF_RUNNING)) == (IFF_UP | IFF_RUNNING)) {
		lxn_stop(n);
		lxn_init(n);
	}
	n->inside = NULL;
	rw_exit(&n->lock);
}

/* The card is here again: as it was before. */
static void
back_run(void *a)
{
	struct lxn *n = a;
	struct ifnet *ifp = &n->ic.ic_if;

	rw_enter_write(&n->lock);
	if (!n->gone && (ifp->if_flags & (IFF_UP | IFF_RUNNING)) == IFF_UP && lxn_init(n) != 0)
		printf("%s: it does not work any more\n", ifp->if_xname);
	rw_exit_write(&n->lock);
}

static void back_soon(void *a) { struct lxn *n = a; if (!n->gone) task_add(n->tq, &n->back_task); }

static int
lxn_ioctl(struct ifnet *ifp, u_long cmd, caddr_t data)
{
	struct lxn *n = N(ifp);
	u_int generation = n->generation;
	int e, s;

	e = rw_enter(&n->lock, RW_WRITE | RW_INTR);
	if (e != 0)
		return (e);
	if (generation != n->generation) {
		rw_exit(&n->lock);
		return (ENXIO);
	}
	switch (cmd) {
	case SIOCSIFADDR:
		ifp->if_flags |= IFF_UP;
		/* FALLTHROUGH */
	case SIOCSIFFLAGS:
		if (ifp->if_flags & IFF_UP) {
			if (!(ifp->if_flags & IFF_RUNNING))
				e = lxn_init(n);
		} else if (ifp->if_flags & IFF_RUNNING)
			lxn_stop(n);
		break;
	default:
		s = splnet();
		e = ieee80211_ioctl(ifp, cmd, data);
		splx(s);
	}
	if (e == ENETRESET) {
		e = 0;
		if ((ifp->if_flags & (IFF_UP | IFF_RUNNING)) == (IFF_UP | IFF_RUNNING)) {
			lxn_stop(n);
			e = lxn_init(n);
		}
	}
	rw_exit(&n->lock);
	return (e);
}

static int
lxn_media_change(struct ifnet *ifp)
{
	struct lxn *n = N(ifp);
	int e = ieee80211_media_change(ifp);

	if (e != ENETRESET)
		return (e);
	e = 0;
	if ((ifp->if_flags & (IFF_UP | IFF_RUNNING)) == (IFF_UP | IFF_RUNNING)) {
		lxn_stop(n);
		e = lxn_init(n);
	}
	return (e);
}

/* ---- a card comes and goes ---- */

static void
channels(struct lxn *n)
{
	struct ieee80211com *ic = &n->ic;
	const struct lx_caps *c = &n->caps;
	int i;

	for (i = 0; i < c->nchans; i++) {
		const struct lx_chan *f = &c->chans[i];
		struct ieee80211_channel *o = &ic->ic_channels[f->number];

		o->ic_freq = f->freq;
		if (f->band == LX_BAND2)
			o->ic_flags = IEEE80211_CHAN_2GHZ | IEEE80211_CHAN_OFDM | (c->cck ? IEEE80211_CHAN_CCK | IEEE80211_CHAN_DYN : 0);
		else
			o->ic_flags = IEEE80211_CHAN_A;
		if (f->passive)
			o->ic_flags |= IEEE80211_CHAN_PASSIVE;
		if (c->ht != 0)
			o->ic_flags |= IEEE80211_CHAN_HT;
		if (f->ht40)
			o->ic_flags |= IEEE80211_CHAN_40MHZ;
		if (c->has_vht && f->band == LX_BAND5) {
			o->ic_flags |= IEEE80211_CHAN_VHT;
			if (f->vht80)
				o->ic_xflags |= IEEE80211_CHANX_80MHZ;
			if (f->vht160)
				o->ic_xflags |= IEEE80211_CHANX_160MHZ;
		}
		if (c->has_he)
			o->ic_xflags |= IEEE80211_CHANX_HE;
	}
}

/*
 * A driver starts its card anew (lx_pci_again()). The interface stays, with
 * its addresses and with the network it is to join, and waits without a card.
 */
void
lxn_park(struct lxn *n)
{
	n->generation++;
	rw_enter_write(&n->lock);
	n->gone = 1;
	lxn_stop(n);
	n->closing = 1;
	rw_exit_write(&n->lock);
	timeout_del(&n->back);
	timeout_del(&n->scan_later);
	taskq_barrier(n->tq);
	n->ic.ic_if.if_softc = NULL;
	n->m = NULL;
	n->dev = NULL;
}

static struct lxn *
take_back(struct lxm *m, struct device *dev, const struct lx_caps *c)
{
	struct lxn *n;

	LIST_FOREACH(n, &all, link)
		if (n->m == NULL && IEEE80211_ADDR_EQ(n->caps.addr, c->addr) && strcmp(n->ic.ic_if.if_xname, dev->dv_xname) == 0)
			break;
	if (n == NULL)
		return (NULL);
	rw_enter_write(&n->lock);
	n->m = m;
	n->dev = dev;
	n->caps = *c;
	n->ic.ic_if.if_softc = dev;
	n->gone = 0;
	rw_exit_write(&n->lock);
	timeout_add_msec(&n->back, 100);	/* (the driver comes to its end first) */
	return (n);
}

/* No driver has taken the card of those that wait. */
void
lxn_park_end(void)
{
	struct lxn *n, *next;

	LIST_FOREACH_SAFE(n, &all, link, next)
		if (n->m == NULL)
			lxn_detach(n);
}

struct lxn *
lxn_attach(struct lxm *m, struct device *dev, const struct lx_caps *c)
{
	struct lxn *n = take_back(m, dev, c);
	struct ieee80211com *ic;
	struct ifnet *ifp;

	if (n != NULL)
		return (n);
	n = malloc(sizeof(*n), M_DEVBUF, M_NOWAIT | M_ZERO);
	if (n == NULL)
		return (NULL);
	n->tq = taskq_create("lxwlan", 1, IPL_NET, 0);
	if (n->tq == NULL) {
		free(n, M_DEVBUF, sizeof(*n));
		return (NULL);
	}
	ic = &n->ic;
	ifp = &ic->ic_if;
	n->m = m;
	n->dev = dev;
	n->caps = *c;
	rw_init(&n->lock, "lxwlan");
	task_set(&n->state_task, state_run, n);
	task_set(&n->scan_task, scan_done, n);
	task_set(&n->bg_task, bg_run, n);
	task_set(&n->roam_task, roam_run, n);
	task_set(&n->key_task, keys_run, n);
	task_set(&n->ba_task, ba_run, n);
	task_set(&n->prep_task, prep_run, n);
	task_set(&n->update_task, update_run, n);
	task_set(&n->event_task, event_run, n);
	task_set(&n->again_task, again_run, n);
	task_set(&n->back_task, back_run, n);
	timeout_set(&n->back, back_soon, n);
	timeout_set(&n->scan_later, scan_again, n);
	timeout_set(&n->watch, watch, n);

	ic->ic_phytype = IEEE80211_T_OFDM;
	ic->ic_opmode = IEEE80211_M_STA;
	ic->ic_state = IEEE80211_S_INIT;
	ic->ic_caps = IEEE80211_C_QOS | IEEE80211_C_WEP | IEEE80211_C_RSN | IEEE80211_C_SCANALL | IEEE80211_C_SCANALLBAND |
	    IEEE80211_C_SHSLOT | IEEE80211_C_SHPREAMBLE;
	if (c->mfp)
		ic->ic_caps |= IEEE80211_C_MFP;
	if (c->ampdu)
		ic->ic_caps |= IEEE80211_C_TX_AMPDU | IEEE80211_C_ADDBA_DRIVER;	/* (lxn_ba_wanted() or open_for_data(); an agreement that net80211 makes by itself is one the card knows nothing of) */
	if (c->own_ba)
		ic->ic_caps |= IEEE80211_C_ADDBA_OFFLOAD;
	if (c->ht != 0) {
		ic->ic_htcaps = c->ht;
		ic->ic_ampdu_params = c->ht_ampdu;
		memcpy(ic->ic_sup_mcs, c->ht_mcs, sizeof(ic->ic_sup_mcs));
		ic->ic_tx_mcs_set = c->ht_tx != 0 ? c->ht_tx : IEEE80211_TX_MCS_SET_DEFINED;
	}
	if (c->has_vht) {
		ic->ic_vhtcaps = c->vht;
		ic->ic_vht_rxmcs = c->vht_rx;
		ic->ic_vht_txmcs = c->vht_tx;
		ic->ic_vht_rx_max_lgi_mbit_s = c->vht_rx_max;
		ic->ic_vht_tx_max_lgi_mbit_s = c->vht_tx_max;
	}
	if (c->has_he) {
		memcpy(ic->ic_he_mac_cap, c->he_mac, min(sizeof(c->he_mac), sizeof(ic->ic_he_mac_cap)));
		memcpy(ic->ic_he_phy_cap, c->he_phy, min(sizeof(c->he_phy), sizeof(ic->ic_he_phy_cap)));
		ic->ic_he_rxmcs_80 = c->he_rx80;
		ic->ic_he_txmcs_80 = c->he_tx80;
		ic->ic_he_rxmcs_160 = c->he_rx160;
		ic->ic_he_txmcs_160 = c->he_tx160;
		ic->ic_he_rxmcs_80p80 = ic->ic_he_txmcs_80p80 = 0xffff;
	}
	ic->ic_sup_rates[IEEE80211_MODE_11A] = ieee80211_std_rateset_11a;
	if (c->cck)
		ic->ic_sup_rates[IEEE80211_MODE_11B] = ieee80211_std_rateset_11b;
	ic->ic_sup_rates[IEEE80211_MODE_11G] = ieee80211_std_rateset_11g;
	channels(n);
	ic->ic_ibss_chan = &ic->ic_channels[1];
	ic->ic_max_rssi = 0;		/* dBm */
	IEEE80211_ADDR_COPY(ic->ic_myaddr, c->addr);

	ifp->if_softc = dev;
	ifp->if_flags = IFF_BROADCAST | IFF_SIMPLEX | IFF_MULTICAST;
	ifp->if_ioctl = lxn_ioctl;
	ifp->if_start = lxn_start;
	strlcpy(ifp->if_xname, dev->dv_xname, IFNAMSIZ);
	if_attach(ifp);
	ieee80211_ifattach(ifp);
	n->newstate = ic->ic_newstate;
	ic->ic_newstate = lxn_newstate;
	ic->ic_bgscan_start = lxn_bgscan;
	ic->ic_bgscan_done = lxn_roam;
	ic->ic_set_key = lxn_set_key;
	ic->ic_updateprot = lxn_update;
	ic->ic_updateslot = lxn_update;
	ic->ic_updateedca = lxn_update;
	ic->ic_updatechan = lxn_update;
	ic->ic_ampdu_rx_start = lxn_rx_ba;
	ic->ic_ampdu_rx_stop = lxn_rx_ba_stop;
	ic->ic_ampdu_tx_start = lxn_tx_ba;
	ic->ic_ampdu_tx_stop = lxn_tx_ba_stop;
	ieee80211_media_init(ifp, lxn_media_change, ieee80211_media_status);
	LIST_INSERT_HEAD(&all, n, link);
	printf("%s: %s, address %s\n", ifp->if_xname, c->name, ether_sprintf(ic->ic_myaddr));
	return (n);
}

void
lxn_detach(struct lxn *n)
{
	struct ifnet *ifp = &n->ic.ic_if;

	LIST_REMOVE(n, link);
	n->generation++;
	rw_enter_write(&n->lock);
	n->gone = 1;
	lxn_stop(n);
	n->closing = 1;
	rw_exit_write(&n->lock);
	timeout_del(&n->watch);
	timeout_del(&n->scan_later);
	timeout_del(&n->back);
	taskq_destroy(n->tq);
	ieee80211_ifdetach(ifp);
	if_detach(ifp);
	free(n, M_DEVBUF, sizeof(*n));
}

/* The machine goes to sleep, or wakes up. */
void
lxn_power(struct device *dev, int on)
{
	struct lxn *n;
	struct ifnet *ifp;

	LIST_FOREACH(n, &all, link) {
		if (n->dev != dev)
			continue;
		ifp = &n->ic.ic_if;
		rw_enter_write(&n->lock);
		if (!on) {
			lxn_stop(n);
			n->slept = 1;
		} else {
			n->slept = 0;
			if (ifp->if_flags & IFF_UP)
				lxn_init(n);
		}
		rw_exit_write(&n->lock);
	}
}
