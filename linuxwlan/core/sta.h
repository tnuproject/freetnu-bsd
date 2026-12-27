/* What mac.c and rate.c keep around the structures that the drivers see. */
#ifndef _LXWLAN_STA_H
#define _LXWLAN_STA_H

struct lxm;
struct lx_rate;

struct mvif {
	struct lxm		*m;
	struct wireless_dev	 wdev;
	struct ieee80211_vif	 vif;		/* the last one: the driver's part follows */
};
struct msta {
	struct lxm		*m;
	struct lx_rate		*rate;		/* only where the driver does not choose */
	struct ieee80211_sta	 sta;		/* the last one */
};
#define MVIF(v)	container_of(v, struct mvif, vif)
#define MSTA(s)	container_of(s, struct msta, sta)

const struct ieee80211_ops *hw_ops(struct ieee80211_hw *);
struct lx_rate *lx_rate_new(struct ieee80211_hw *, struct ieee80211_sta *, int band);
void	lx_rate_choose(struct ieee80211_hw *, struct ieee80211_sta *, struct sk_buff *, struct ieee80211_tx_info *);
void	lx_rate_result(struct ieee80211_sta *, struct ieee80211_tx_info *);

#endif
