/* Neighbour awareness networking of MediaTek's Wi-Fi 7 cards: not here, and nobody asks for it. */
#include "../../include/lx.h"
#include "../../mt76/mt7925/mt7925.h"
#include "../../mt76/mt7925/nan.h"

int mt7925_nan_update_phy_setting(struct mt792x_dev *dev) { return (-EOPNOTSUPP); }
struct ieee80211_chanctx_conf *mt7925_nan_seed_link_sta(struct mt792x_dev *dev, struct ieee80211_link_sta *l) { return (NULL); }
int mt7925_nan_enable(struct ieee80211_vif *v, struct mt792x_dev *dev, struct cfg80211_nan_conf *c) { return (-EOPNOTSUPP); }
int mt7925_nan_disable(struct ieee80211_vif *v, struct mt792x_dev *dev) { return (0); }
int mt7925_nan_change_configure(struct ieee80211_vif *v, struct mt792x_dev *dev, struct cfg80211_nan_conf *c) { return (-EOPNOTSUPP); }
void mt7925_nan_mcu_event(struct mt792x_dev *dev, struct sk_buff *skb) { }
void mt7925_nan_local_sched_changed(struct mt792x_dev *dev, struct ieee80211_vif *v) { }
int mt792x_nan_set_peer_schedule(struct mt792x_dev *dev, struct ieee80211_sta *sta) { return (-EOPNOTSUPP); }
int mt792x_nan_set_peer_rec(struct mt76_dev *dev, struct ieee80211_sta *sta) { return (0); }
int mt792x_nan_map_sta_rec(struct mt76_dev *dev, struct ieee80211_vif *v, struct ieee80211_sta *sta) { return (0); }
void mt7925_nan_deferred_work(struct work_struct *w) { }
