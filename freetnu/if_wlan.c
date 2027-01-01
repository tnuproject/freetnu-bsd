/*
 * Joining wireless networks, for FreeTNU's `wifi` command.
 *
 * A wireless driver from OpenBSD brings net80211(9) with it: scanning,
 * association, WPA2 and WPA3, encryption, rates and aggregation all
 * happen there and in the driver. FreeTNU's stack sees an interface that
 * takes Ethernet frames and has a link once the network is joined; what is
 * left to do is what ifconfig(8) does on OpenBSD: say which network, with
 * which key, and list what is in range.
 *
 * As in if_freetnu.c, requests are noted here and carried out by a task on
 * systq. The radio is off until somebody wants it: a card without a
 * network to join would scan for ever.
 */
#include <sys/param.h>
#include <sys/systm.h>
#include <sys/mbuf.h>
#include <sys/socket.h>
#include <sys/sockio.h>
#include <sys/device.h>
#include <sys/task.h>
#include <sys/timeout.h>
#include <sys/queue.h>

#include <net/if.h>
#include <net/if_var.h>
#include <net/if_media.h>

#include <netinet/in.h>
#include <netinet/if_ether.h>

#include <net80211/ieee80211_var.h>
#include <net80211/ieee80211_ioctl.h>
#include <net80211/ieee80211_priv.h>

#include <freetnu.h>
#include <freetnu/if_freetnu.h>

/* how long the radio stays on for a scan nobody followed up, seconds */
#define FREETNU_SCAN_TIME	30

/* Shared with kernel/src/drivers/net/bsd.rs. */
struct freetnu_wlan_node {
	uint8_t		 n_bssid[IEEE80211_ADDR_LEN];
	uint8_t		 n_ssid_len;
	uint8_t		 n_ssid[IEEE80211_NWID_LEN];
	uint8_t		 n_channel;
	int8_t		 n_dbm;
	/* 1 WPA1, 2 WPA2 and 4 WPA3 with a password, 8 802.1X, 16 others,
	 * 32 without a password, but encrypted (OWE) */
	uint8_t		 n_rsn;
	uint8_t		 n_privacy;
	/* of the station itself: how it is or will be joined, as in n_rsn
	 * (6: WPA2 with SHA-256; 8: 802.1X, 12: with SHA-256; 32) */
	uint8_t		 n_akm;
	uint8_t		 n_refused;	/* times the password was wrong */
	uint8_t		 n_mfp;		/* the card can do WPA3 */
	uint16_t	 n_intval;
	uint16_t	 n_freq;	/* MHz */
	uint16_t	 n_capinfo;
	uint32_t	 n_scans;	/* of the station: scans that ended */
	uint32_t	 n_assocs;	/* ... and how often it was let in */
	uint8_t		 n_ie_len;	/* the RSN element, without its head */
	uint8_t		 n_ie[95];
};

/* Called from Rust. */
int	freetnu_wlan_state(struct freetnu_if *, struct freetnu_wlan_node *);
int	freetnu_wlan_nodes(struct freetnu_if *, struct freetnu_wlan_node *,
	    int);
void	freetnu_wlan_join(struct freetnu_if *, const uint8_t *, size_t,
	    const uint8_t *, const uint8_t *, const uint8_t *, size_t, int);
void	freetnu_wlan_pmk(struct freetnu_if *, const uint8_t *,
	    const uint8_t *);
int	freetnu_wlan_channels(struct freetnu_if *, uint16_t *, int);
void	freetnu_wlan_leave(struct freetnu_if *);
int	freetnu_wlan_count(struct freetnu_if *, int, const char **,
	    uint32_t *);
int	freetnu_wlan_scan(struct freetnu_if *);

/* In Rust (net/wlan/sae.rs). */
int	freetnu_sae_hunt(const uint8_t *, size_t, const uint8_t *,
	    const uint8_t *, uint8_t *);
int	freetnu_owe_new(uint8_t *, uint8_t *);
int	freetnu_owe_key(const uint8_t *, const uint8_t *, const uint8_t *,
	    uint8_t *);

int
freetnu_wlan_is(struct ifnet *ifp)
{
	/* ieee80211_ifattach() sets it before if_attach() is through */
	return (ifp->if_output == ieee80211_output);
}

/* Should the radio be on? */
int
freetnu_wlan_wanted(struct freetnu_if *fi)
{
	return (fi->fi_ssid_len != 0 || getuptime() < fi->fi_scan_until);
}

/*
 * The signal in dBm. Some drivers report it (as a positive number, or as
 * the low byte of a negative one), others a value up to ic_max_rssi whose
 * unit is theirs: those are spread over what a receiver can hear.
 */
static int
freetnu_wlan_dbm(struct ieee80211com *ic, const struct ieee80211_node *ni)
{
	int rssi = (*ic->ic_node_getrssi)(ic, ni) & 0xff;

	if (ic->ic_max_rssi != 0)
		return (-95 + MIN(rssi, ic->ic_max_rssi) * 60 /
		    ic->ic_max_rssi);
	return (rssi < 128 ? -rssi : rssi - 256);
}

static void
freetnu_wlan_node(struct ieee80211com *ic, const struct ieee80211_node *ni,
    struct freetnu_wlan_node *n)
{
	memset(n, 0, sizeof(*n));
	memcpy(n->n_bssid, ni->ni_bssid, sizeof(n->n_bssid));
	n->n_ssid_len = MIN(ni->ni_esslen, sizeof(n->n_ssid));
	memcpy(n->n_ssid, ni->ni_essid, n->n_ssid_len);
	if (ni->ni_chan != NULL && ni->ni_chan != IEEE80211_CHAN_ANYC) {
		n->n_channel = ieee80211_chan2ieee(ic, ni->ni_chan);
		n->n_freq = ni->ni_chan->ic_freq;
	}
	n->n_capinfo = ni->ni_capinfo;
	if (ni->ni_rsnie != NULL && ni->ni_rsnie[0] == IEEE80211_ELEMID_RSN &&
	    ni->ni_rsnie[1] <= sizeof(n->n_ie)) {
		n->n_ie_len = ni->ni_rsnie[1];
		memcpy(n->n_ie, &ni->ni_rsnie[2], n->n_ie_len);
	}
	n->n_dbm = freetnu_wlan_dbm(ic, ni);
	n->n_privacy = (ni->ni_capinfo & IEEE80211_CAPINFO_PRIVACY) != 0;
	n->n_intval = ni->ni_intval;
	if (ni->ni_rsnprotos & IEEE80211_PROTO_WPA)
		n->n_rsn |= 1;
	if (ni->ni_rsnprotos & IEEE80211_PROTO_RSN) {
		if (ni->ni_supported_rsnakms &
		    (IEEE80211_AKM_PSK | IEEE80211_AKM_SHA256_PSK))
			n->n_rsn |= 2;
		if (ni->ni_supported_rsnakms & IEEE80211_AKM_SAE)
			n->n_rsn |= 4;
		if (ni->ni_supported_rsnakms &
		    (IEEE80211_AKM_8021X | IEEE80211_AKM_SHA256_8021X))
			n->n_rsn |= 8;
		if (ni->ni_supported_rsnakms & IEEE80211_AKM_OWE)
			n->n_rsn |= 32;
		if ((n->n_rsn & (2 | 4 | 8 | 32)) == 0)
			n->n_rsn |= 16;	/* one that net80211 has no name for */
	}
}

/*
 * The password element of WPA3 for this access point: hash-to-element, or
 * hunting and pecking for those that came before it.
 */
int
freetnu_wlan_sae_pwe(struct ieee80211com *ic, const struct ieee80211_node *ni)
{
	if (ni->ni_rsnxecaps & IEEE80211_RSNXECAP_H2E)
		return (ieee80211_sae_derive_password_elem(ic->ic_sae_pwe,
		    ic->ic_sae_pt, ic->ic_myaddr, ni->ni_macaddr));
	return (freetnu_sae_hunt(ic->ic_sae_pass, ic->ic_sae_passlen,
	    ic->ic_myaddr, ni->ni_macaddr, ic->ic_sae_pwe));
}

/*
 * Enhanced Open (OWE, RFC 8110): networks without a password that encrypt
 * nevertheless. An access point has either only that, or an open network as
 * ever which names a second one, hidden, that has it ("transition mode").
 * Before each choice among what a scan has found: does the network that was
 * asked for have it? If its handshake came to nothing three times, the open
 * one is taken after all.
 */
#define OWE_TRIES	3

void
freetnu_owe_choose(struct ieee80211com *ic)
{
	struct ieee80211_node *ni, *twin;
	const uint8_t *essid = ic->ic_open_essid;
	uint8_t len = ic->ic_open_len;
	int owe = 0;

	if ((ic->ic_caps & (IEEE80211_C_MFP | IEEE80211_C_RSN)) ==
	    (IEEE80211_C_MFP | IEEE80211_C_RSN)) {
		RBT_FOREACH(ni, ieee80211_tree, &ic->ic_tree) {
			if (ni->ni_esslen != ic->ic_open_len ||
			    memcmp(ni->ni_essid, ic->ic_open_essid,
			    ic->ic_open_len) != 0)
				continue;
			if (ni->ni_supported_rsnakms & IEEE80211_AKM_OWE) {
				essid = ic->ic_open_essid;
				len = ic->ic_open_len;
				owe = 1;
				break;
			}
			if (ni->ni_owe_len == 0 ||
			    ISSET(ni->ni_capinfo, IEEE80211_CAPINFO_PRIVACY) ||
			    ic->ic_owe_fails >= OWE_TRIES)
				continue;
			twin = ieee80211_find_node(ic, ni->ni_owe_bssid);
			if (twin == NULL ||
			    !(twin->ni_supported_rsnakms & IEEE80211_AKM_OWE))
				continue;
			/* its beacons do not say the name, this one's do */
			twin->ni_esslen = ni->ni_owe_len;
			memset(twin->ni_essid, 0, sizeof(twin->ni_essid));
			memcpy(twin->ni_essid, ni->ni_owe_essid,
			    ni->ni_owe_len);
			essid = ni->ni_owe_essid;
			len = ni->ni_owe_len;
			owe = 1;
		}
	}
	memset(ic->ic_des_essid, 0, sizeof(ic->ic_des_essid));
	memcpy(ic->ic_des_essid, essid, len);
	ic->ic_des_esslen = len;
	ic->ic_owe_ready = 0;
	if (owe) {
		ic->ic_rsnprotos = IEEE80211_PROTO_RSN;
		ic->ic_rsnakms = IEEE80211_AKM_OWE;
		ic->ic_rsngroupcipher = IEEE80211_CIPHER_CCMP;
		ic->ic_rsnciphers = IEEE80211_CIPHER_CCMP;
		ic->ic_flags |= IEEE80211_F_RSNON | IEEE80211_F_MFPR;
	} else if (ISSET(ic->ic_flags, IEEE80211_F_RSNON)) {
		ieee80211_disable_rsn(ic);
		ic->ic_flags &= ~IEEE80211_F_MFPR;
	}
}

/* For the association request: a public key that is made for it. */
u_int8_t *
freetnu_owe_element(struct ieee80211com *ic, u_int8_t *frm)
{
	ic->ic_owe_ready = 0;
	if (ic->ic_owe_fails < UINT8_MAX)
		ic->ic_owe_fails++;
	if (freetnu_owe_new(ic->ic_owe_secret, ic->ic_owe_public) != 0)
		return (frm);
	*frm++ = IEEE80211_ELEMID_EXTENSION;
	*frm++ = 1 + 2 + sizeof(ic->ic_owe_public);
	*frm++ = IEEE80211_ELEMID_EXT_OWE_DH;
	*frm++ = 19;	/* the group: NIST P-256 */
	*frm++ = 0;
	memcpy(frm, ic->ic_owe_public, sizeof(ic->ic_owe_public));
	return (frm + sizeof(ic->ic_owe_public));
}

/* `ie`: what came back, or NULL. With it goes the key of the handshake. */
int
freetnu_owe_answer(struct ieee80211com *ic, const u_int8_t *ie)
{
	int e = -1;

	if (ie != NULL && ie[1] == 1 + 2 + sizeof(ic->ic_owe_public) &&
	    ie[3] == 19 && ie[4] == 0)
		e = freetnu_owe_key(ic->ic_owe_secret, ic->ic_owe_public,
		    &ie[5], ic->ic_owe_pmk);
	explicit_bzero(ic->ic_owe_secret, sizeof(ic->ic_owe_secret));
	ic->ic_owe_ready = e == 0;
	if (e != 0) {
		printf("%s: the access point sent no public key that can be "
		    "used\n", ic->ic_if.if_xname);
		/* It will not next time either: ieee80211_watchdog() goes on
		 * to look for another one, or for the open twin. */
		ic->ic_owe_fails = OWE_TRIES;
		if (ic->ic_mgt_timer > 1)
			ic->ic_mgt_timer = 1;
	}
	return (e);
}

/*
 * The drivers from Linux choose their rates by themselves, and net80211 would
 * say MCS 0 for ever: what the last frame came at, or 0.
 */
int
freetnu_wlan_mbps(struct freetnu_if *fi)
{
	return (fi->fi_wlan && !fi->fi_dead ?
	    ((struct ieee80211com *)fi->fi_ifp)->ic_mbps : 0);
}

/* Where the station is; `n` describes the network it is in or joining. */
int
freetnu_wlan_state(struct freetnu_if *fi, struct freetnu_wlan_node *n)
{
	struct ieee80211com *ic = (void *)fi->fi_ifp;

	memset(n, 0, sizeof(*n));
	if (fi->fi_dead || !ISSET(fi->fi_ifp->if_flags, IFF_RUNNING) ||
	    ic->ic_bss == NULL)
		return (IEEE80211_S_INIT);
	if (ic->ic_state >= IEEE80211_S_AUTH) {
		freetnu_wlan_node(ic, ic->ic_bss, n);
		if (ISSET(ic->ic_flags, IEEE80211_F_RSNON))
			n->n_akm =
			    ic->ic_bss->ni_rsnakms == IEEE80211_AKM_SAE ? 4 :
			    ic->ic_bss->ni_rsnakms == IEEE80211_AKM_SHA256_PSK ?
			    6 :
			    ic->ic_bss->ni_rsnakms == IEEE80211_AKM_8021X ? 8 :
			    ic->ic_bss->ni_rsnakms ==
			    IEEE80211_AKM_SHA256_8021X ? 12 :
			    ic->ic_bss->ni_rsnakms == IEEE80211_AKM_OWE ? 32 :
			    2;
		/* the encrypted twin of an open network goes by its name */
		if (ic->ic_open && ISSET(ic->ic_flags, IEEE80211_F_RSNON) &&
		    ic->ic_state == IEEE80211_S_RUN) {
			n->n_ssid_len = ic->ic_open_len;
			memcpy(n->n_ssid, ic->ic_open_essid, n->n_ssid_len);
		}
	}
	n->n_scans = ic->ic_scans;
	n->n_assocs = ic->ic_assocs;
	n->n_refused = ic->ic_refused;
	n->n_mfp = (ic->ic_caps & IEEE80211_C_MFP) != 0;
	/* associated, but the keys are not agreed on yet: 5 */
	if (ic->ic_state == IEEE80211_S_RUN &&
	    !LINK_STATE_IS_UP(fi->fi_ifp->if_link_state))
		return (IEEE80211_S_RUN + 1);
	return (ic->ic_state);
}

int
freetnu_wlan_nodes(struct freetnu_if *fi, struct freetnu_wlan_node *n, int max)
{
	struct ieee80211com *ic = (void *)fi->fi_ifp;
	struct ieee80211_node *ni;
	int count = 0;

	if (fi->fi_dead)
		return (0);
	RBT_FOREACH(ni, ieee80211_tree, &ic->ic_tree) {
		if (count == max)
			break;
		/* not a network: a neighbour seen without a beacon */
		if (ni->ni_intval == 0 || ni->ni_chan == IEEE80211_CHAN_ANYC)
			continue;
		freetnu_wlan_node(ic, ni, &n[count++]);
	}
	return (count);
}

/*
 * What net80211 counted, one at a time: `i` from 0 until -1 comes back. The
 * reason why frames are dropped or a network is refused is in here.
 */
int
freetnu_wlan_count(struct freetnu_if *fi, int i, const char **name,
    uint32_t *value)
{
	struct ieee80211com *ic = (void *)fi->fi_ifp;
#define S(f)	{ #f, offsetof(struct ieee80211_stats, is_ ## f) }
	static const struct { const char *name; size_t off; } s[] = {
		S(rx_dup), S(rx_wrongbss), S(rx_wrongdir), S(rx_notassoc),
		S(rx_nowep), S(rx_unencrypted), S(rx_wepfail), S(rx_decap),
		S(rx_elem_missing), S(rx_elem_toosmall), S(rx_badchan),
		S(rx_chanmismatch), S(rx_ssidmismatch), S(rx_auth_fail),
		S(rx_assoc_norate), S(rx_assoc_badrsnie), S(rx_deauth),
		S(rx_disassoc), S(rx_unauth), S(rx_nombuf), S(tx_nombuf),
		S(tx_nonode), S(tx_noauth), S(node_timeout),
		S(rx_eapol_key), S(rx_eapol_replay), S(rx_eapol_badmic),
		S(ccmp_replays), S(ccmp_dec_errs), S(cmac_replays),
		S(cmac_icv_errs), S(pbac_errs), S(ht_nego_no_mandatory_mcs),
		S(ht_nego_no_basic_mcs), S(ht_nego_bad_crypto),
		S(ht_rx_ba_agreements), S(ht_tx_ba_agreements),
		S(ht_rx_ba_frame_lost), S(ht_rx_ba_timeout),
	};
#undef S

	if (i < 0 || i >= nitems(s))
		return (-1);
	*name = s[i].name;
	*value = *(uint32_t *)((char *)&ic->ic_stats + s[i].off);
	return (0);
}

/*
 * `psk`: 32 bytes, or NULL for an open network. `pt`: 64 bytes, what WPA3
 * makes its password element from, or NULL if it cannot be used; `pass`: the
 * password itself, for access points that need it. `eap`: a network of a
 * company, where freetnu_wlan_pmk() brings the key later.
 */
void
freetnu_wlan_join(struct freetnu_if *fi, const uint8_t *ssid, size_t len,
    const uint8_t *psk, const uint8_t *pt, const uint8_t *pass, size_t plen,
    int eap)
{
	if (fi->fi_dead || len > sizeof(fi->fi_ssid))
		return;
	memset(fi->fi_ssid, 0, sizeof(fi->fi_ssid));
	memcpy(fi->fi_ssid, ssid, len);
	fi->fi_ssid_len = len;
	explicit_bzero(fi->fi_psk, sizeof(fi->fi_psk));
	fi->fi_has_psk = psk != NULL;
	if (psk != NULL)
		memcpy(fi->fi_psk, psk, sizeof(fi->fi_psk));
	explicit_bzero(fi->fi_pt, sizeof(fi->fi_pt));
	explicit_bzero(fi->fi_pass, sizeof(fi->fi_pass));
	fi->fi_has_pt = pt != NULL && plen <= sizeof(fi->fi_pass);
	fi->fi_pass_len = 0;
	if (fi->fi_has_pt) {
		memcpy(fi->fi_pt, pt, sizeof(fi->fi_pt));
		memcpy(fi->fi_pass, pass, plen);
		fi->fi_pass_len = plen;
	}
	fi->fi_eap = eap;
	fi->fi_pmk_new = 0;
	explicit_bzero(fi->fi_pmk, sizeof(fi->fi_pmk));
	fi->fi_wlan_changed = 1;
	fi->fi_tries = 0;
	task_add(systq, &fi->fi_task);
}

/* The key that 802.1X came to with this access point. */
void
freetnu_wlan_pmk(struct freetnu_if *fi, const uint8_t *bssid,
    const uint8_t *pmk)
{
	if (fi->fi_dead || !fi->fi_eap)
		return;
	memcpy(fi->fi_pmk, pmk, sizeof(fi->fi_pmk));
	memcpy(fi->fi_pmk_bssid, bssid, sizeof(fi->fi_pmk_bssid));
	fi->fi_pmk_new = 1;
	task_add(systq, &fi->fi_task);
}

/* The channels that the card may use: MHz, + 0x8000 where it only listens. */
int
freetnu_wlan_channels(struct freetnu_if *fi, uint16_t *freq, int max)
{
	struct ieee80211com *ic = (void *)fi->fi_ifp;
	int i, n = 0;

	if (fi->fi_dead)
		return (0);
	for (i = 0; i <= IEEE80211_CHAN_MAX && n < max; i++) {
		if (ic->ic_channels[i].ic_flags == 0)
			continue;
		freq[n++] = ic->ic_channels[i].ic_freq |
		    (ic->ic_channels[i].ic_flags & IEEE80211_CHAN_PASSIVE ?
		    0x8000 : 0);
	}
	return (n);
}

void
freetnu_wlan_leave(struct freetnu_if *fi)
{
	fi->fi_scan_until = 0;
	freetnu_wlan_join(fi, NULL, 0, NULL, NULL, NULL, 0, 0);
}

int
freetnu_wlan_scan(struct freetnu_if *fi)
{
	if (fi->fi_dead)
		return (ENXIO);
	fi->fi_scan_until = getuptime() + FREETNU_SCAN_TIME;
	fi->fi_scan_asked = 1;
	fi->fi_tries = 0;
	task_add(systq, &fi->fi_task);
	return (0);
}

/* The address of this station: what the drivers and the handshake use. */
void
freetnu_wlan_address(struct freetnu_if *fi, const uint8_t *a)
{
	struct ieee80211com *ic = (struct ieee80211com *)fi->fi_ifp;

	IEEE80211_ADDR_COPY(ic->ic_myaddr, a);
}

/*
 * In freetnu_if_task(), before the interface goes up or down: the network
 * and its key. Drivers read these when they start, so the interface is
 * down while they change (the caller brings it up again).
 */
void
freetnu_wlan_configure(struct freetnu_if *fi)
{
	struct ifnet *ifp = fi->fi_ifp;
	struct ieee80211com *ic = (void *)ifp;
	struct ieee80211_wpapsk psk;
	struct ieee80211_wpasae sae;
	struct ieee80211_wpaparams wpa;
	struct ieee80211_pmk *pmk;
	struct ifreq ifr;
	int left;

	if (fi->fi_scan_until != 0) {
		left = fi->fi_scan_until - getuptime();
		if (left > 0)		/* look again when the time is up */
			timeout_add_sec(&fi->fi_retry, left + 1);
		else
			fi->fi_scan_until = 0;
	}

	if (fi->fi_scan_asked) {
		fi->fi_scan_asked = 0;
		/* associated: look around without leaving the network */
		if (ISSET(ifp->if_flags, IFF_RUNNING) &&
		    ic->ic_state == IEEE80211_S_RUN)
			ieee80211_begin_bgscan(ifp);
	}

	/* `wlandebug`: why each network is taken or passed over, and frames */
	if (freetnu_option("wlandebug"))
		ifp->if_flags |= IFF_DEBUG;

	if (fi->fi_pmk_new && !fi->fi_wlan_changed) {
		/* as SIOCS80211KEYAVAIL and SIOCS80211KEYRUN */
		fi->fi_pmk_new = 0;
		(void)ieee80211_pmksa_add(ic, IEEE80211_AKM_8021X,
		    fi->fi_pmk_bssid, fi->fi_pmk, 0);
		(void)ieee80211_pmksa_add(ic, IEEE80211_AKM_SHA256_8021X,
		    fi->fi_pmk_bssid, fi->fi_pmk, 0);
		explicit_bzero(fi->fi_pmk, sizeof(fi->fi_pmk));
		(void)ieee80211_keyrun(ic, fi->fi_pmk_bssid);
	}

	if (!fi->fi_wlan_changed)
		return;
	fi->fi_wlan_changed = 0;

	if (ISSET(ifp->if_flags, IFF_UP)) {
		memset(&ifr, 0, sizeof(ifr));
		strlcpy(ifr.ifr_name, ifp->if_xname, sizeof(ifr.ifr_name));
		ifr.ifr_flags = ifp->if_flags & ~IFF_UP;
		(void)ifioctl(NULL, SIOCSIFFLAGS, (caddr_t)&ifr, curproc);
	}

	if (ISSET(ifp->if_flags, IFF_DEBUG))
		printf("%s: network of %d letters, %s key\n", ifp->if_xname,
		    fi->fi_ssid_len, fi->fi_has_psk ? "with a" : "no");

	/* as SIOCS80211NWID */
	memset(ic->ic_des_essid, 0, sizeof(ic->ic_des_essid));
	memcpy(ic->ic_des_essid, fi->fi_ssid, fi->fi_ssid_len);
	ic->ic_des_esslen = fi->fi_ssid_len;
	ic->ic_flags &= ~IEEE80211_F_AUTO_JOIN;
	ieee80211_disable_rsn(ic);
	ieee80211_disable_wep(ic);
	ic->ic_flags &= ~IEEE80211_F_SAE_PT;
	explicit_bzero(ic->ic_sae_pass, sizeof(ic->ic_sae_pass));
	ic->ic_sae_passlen = 0;
	ic->ic_sae_failed = 0;
	ic->ic_refused = 0;
	ic->ic_open = fi->fi_ssid_len != 0 && !fi->fi_has_psk && !fi->fi_eap;
	ic->ic_open_len = fi->fi_ssid_len;
	memcpy(ic->ic_open_essid, fi->fi_ssid, sizeof(ic->ic_open_essid));
	ic->ic_owe_fails = 0;
	ic->ic_owe_ready = 0;
	explicit_bzero(ic->ic_owe_pmk, sizeof(ic->ic_owe_pmk));

	/* keys of another user of the same network */
	while ((pmk = TAILQ_FIRST(&ic->ic_pmksa)) != NULL) {
		TAILQ_REMOVE(&ic->ic_pmksa, pmk, pmk_next);
		explicit_bzero(pmk, sizeof(*pmk));
		free(pmk, M_DEVBUF, sizeof(*pmk));
	}

	if (fi->fi_ssid_len != 0 && fi->fi_eap) {
		memset(&wpa, 0, sizeof(wpa));
		wpa.i_enabled = 1;
		wpa.i_protos = IEEE80211_WPA_PROTO_WPA2;
		wpa.i_akms = IEEE80211_WPA_AKM_8021X;
		if (ic->ic_caps & IEEE80211_C_MFP)
			wpa.i_akms |= IEEE80211_WPA_AKM_SHA256_8021X;
		if (ieee80211_ioctl(ifp, SIOCS80211WPAPARMS, (caddr_t)&wpa) ==
		    ENODEV)
			printf("%s: this card cannot do WPA2\n",
			    ifp->if_xname);
		return;
	}
	if (fi->fi_ssid_len == 0 || !fi->fi_has_psk)
		return;

	memset(&psk, 0, sizeof(psk));
	psk.i_enabled = 1;
	memcpy(psk.i_psk, fi->fi_psk, sizeof(psk.i_psk));
	(void)ieee80211_ioctl(ifp, SIOCS80211WPAPSK, (caddr_t)&psk);
	explicit_bzero(&psk, sizeof(psk));

	/*
	 * WPA3 and WPA2 with AES, whichever is the best that both sides can
	 * do. WPA1 and TKIP are broken and stay off, WEP too.
	 */
	memset(&wpa, 0, sizeof(wpa));
	wpa.i_enabled = 1;
	wpa.i_protos = IEEE80211_WPA_PROTO_WPA2;
	wpa.i_akms = IEEE80211_WPA_AKM_PSK;
	if (ic->ic_caps & IEEE80211_C_MFP)
		wpa.i_akms |= IEEE80211_WPA_AKM_SHA256_PSK;
	if ((ic->ic_caps & IEEE80211_C_MFP) && fi->fi_has_pt) {
		memset(&sae, 0, sizeof(sae));
		sae.i_enabled = 1;
		memcpy(sae.i_pt, fi->fi_pt, sizeof(sae.i_pt));
		(void)ieee80211_ioctl(ifp, SIOCS80211WPASAE, (caddr_t)&sae);
		explicit_bzero(&sae, sizeof(sae));
		memcpy(ic->ic_sae_pass, fi->fi_pass, fi->fi_pass_len);
		ic->ic_sae_passlen = fi->fi_pass_len;
		wpa.i_akms |= IEEE80211_WPA_AKM_SAE;
	}
	if (ieee80211_ioctl(ifp, SIOCS80211WPAPARMS, (caddr_t)&wpa) == ENODEV)
		printf("%s: this card cannot do WPA2\n", ifp->if_xname);
}
