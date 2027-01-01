/*
 * Between the two halves of a wireless interface. mac.c speaks to the
 * driver as Linux's mac80211 does; net.c is a driver of OpenBSD's net80211,
 * which scans, joins, has the keys and makes the frames. Their headers use
 * the same names for other things, so what passes is only plain types.
 *
 * lxm_: called by net.c, in mac.c. All but lxm_tx() and lxm_room() may
 * sleep. Errors are positive.
 * lxn_: called by mac.c, in net.c; they do not sleep.
 */
#ifndef _LXWLAN_BRIDGE_H
#define _LXWLAN_BRIDGE_H

#include <sys/types.h>

struct lxm;		/* a card, for mac.c */
struct lxn;		/* its interface, for net.c */
struct device;

#define LX_BAND2	0
#define LX_BAND5	1

struct lx_chan {
	uint16_t	freq;
	uint8_t		number, band;
	uint8_t		passive, ht40, vht80, vht160;
};

/* What the card can do. */
struct lx_caps {
	const char	*name;
	uint8_t		 addr[6];
	int		 nchans;
	struct lx_chan	 chans[64];
	int		 cck;			/* 2.4 GHz with the slow rates */
	uint16_t	 ht;			/* 0: none */
	uint8_t		 ht_mcs[10], ht_ampdu, ht_tx;
	uint32_t	 vht;
	uint16_t	 vht_rx, vht_tx, vht_rx_max, vht_tx_max;
	int		 has_vht, has_he;
	uint8_t		 he_mac[6], he_phy[11];
	uint16_t	 he_rx80, he_tx80, he_rx160, he_tx160;
	int		 ampdu;			/* sends A-MPDUs */
	int		 own_ba;		/* its firmware does their agreements */
	int		 mfp;
};

/* The access point. */
struct lx_ac { uint16_t cwmin, cwmax, txop; uint8_t aifs, acm; };
struct lx_bss {
	uint8_t		bssid[6];
	uint8_t		ssid[32], ssid_len;
	uint16_t	freq;			/* the first 20 MHz */
	uint16_t	width, center;		/* MHz; the middle of it all */
	uint16_t	interval, capinfo, aid;
	uint8_t		dtim;
	uint8_t		tsf[8];
	uint8_t		rates[16];		/* 500 kbit/s; 0x80: basic */
	uint8_t		nrates;
	uint8_t		qos, short_slot, short_preamble, protect, mfp, rsn;
	uint16_t	ht;			/* 0: none */
	uint8_t		ht_mcs[10], ht_ampdu, ht_tx;
	uint16_t	ht_mode;		/* of the operation element */
	uint8_t		has_vht, has_he;
	uint32_t	vht;
	uint16_t	vht_rx, vht_tx;
	uint8_t		he_mac[6], he_phy[11], he_oper[4];
	uint16_t	he_rx80, he_tx80, he_rx160, he_tx160;
	struct lx_ac	ac[4];			/* best effort, background, video, voice */
};

struct lx_scan {
	const uint8_t	*ssid[2];
	uint8_t		 ssid_len[2];
	int		 nssids;
	const uint8_t	*ies[2];		/* of a probe request, by band, after the name */
	int		 ies_len[2];
	uint16_t	 freqs[64];
	int		 nfreqs;
};

struct lx_rx {
	int		 dbm;
	uint8_t		 chan;
	uint8_t		 decrypted;		/* by the card */
	uint8_t		 same_pn;		/* a part of the one before */
	uint8_t		 ordered;		/* the card has put them in order */
	uint32_t	 stamp;
};

/* net.c -> mac.c */
int	 lxm_start(struct lxm *);
void	 lxm_address(struct lxm *, const unsigned char *);
void	 lxm_stop(struct lxm *);
int	 lxm_scan(struct lxm *, const struct lx_scan *);
void	 lxm_scan_stop(struct lxm *);
int	 lxm_scans(struct lxm *);	/* the card does it by itself, and stays with the access point meanwhile */
void	 lxm_flush(struct lxm *);	/* what waits goes out, for a moment */
int	 lxm_join(struct lxm *, const struct lx_bss *);	/* before it is asked for anything */
void	 lxm_prepare(struct lxm *, int assoc);	/* before a further request to authenticate, or to associate */
int	 lxm_assoc(struct lxm *, const struct lx_bss *);
void	 lxm_authorized(struct lxm *);
void	 lxm_update(struct lxm *, const struct lx_bss *);	/* protection, slot, queues */
void	 lxm_leave(struct lxm *);
int	 lxm_key(struct lxm *, int pairwise, int id, const uint8_t *key, int len, uint64_t tsc, const uint64_t *rsc);
void	 lxm_key_gone(struct lxm *, int pairwise, int id);
int	 lxm_has_key(struct lxm *, int pairwise, int id);
uint64_t lxm_pn(struct lxm *, int pairwise, int id, uint64_t);	/* the larger of the two; the card's becomes that */
int	 lxm_ba_tx(struct lxm *, int tid, int step, uint16_t *ssn, int window);
#define LXM_BA_START	0	/* returns the first number in ssn */
#define LXM_BA_RUN	1
#define LXM_BA_STOP	2
int	 lxm_ba_rx(struct lxm *, int tid, int on, uint16_t ssn, int *window);
int	 lxm_room(struct lxm *);
struct lx_out { void *skb; uint8_t *data; };
int	 lxm_buffer(struct lxm *, size_t, struct lx_out *);
void	 lxm_buffer_free(struct lx_out *);
#define LXM_TX_HWKEY	1	/* the card encrypts it; the key's number is given */
#define LXM_TX_PAIRWISE	2
#define LXM_TX_EAPOL	4
void	 lxm_tx(struct lxm *, struct lx_out *, int flags, int keyid);
int	 lxm_rate(struct lxm *);	/* Mbit/s of what was received last */
int	 lxm_watches(struct lxm *);	/* the driver tells when the access point is gone */

/* mac.c -> net.c */
struct lxn *lxn_attach(struct lxm *, struct device *, const struct lx_caps *);
void	 lxn_detach(struct lxn *);
void	 lxn_park(struct lxn *);	/* it waits for its card, which lxn_attach() brings back */
void	*lxn_rx_buffer(size_t, uint8_t **);
void	 lxn_rx(struct lxn *, void *, const struct lx_rx *);
void	 lxn_scan_done(struct lxn *);
#define LXN_BEACONS	0	/* they do not come any more */
#define LXN_GONE	1	/* the connection is over */
#define LXN_AGAIN	2	/* the card has to be started again */
void	 lxn_event(struct lxn *, int);
void	 lxn_answered(struct lxn *);	/* it has acknowledged a frame */
void	 lxn_ba_wanted(struct lxn *, int tid);
void	 lxn_ba_unwanted(struct lxn *, int tid);
void	 lxn_ba_offl(struct lxn *, int tid, int on);	/* the firmware has agreed by itself to receive */
void	 lxn_room(struct lxn *);

#endif
