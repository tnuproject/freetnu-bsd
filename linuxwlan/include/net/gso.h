/* No packet larger than the link carries comes from net80211 (skb_is_gso()). */
#ifndef _LX_NET_GSO_H
#define _LX_NET_GSO_H
#include <linux/skbuff.h>
#define skb_gso_segment(s, f)	((struct sk_buff *)ERR_PTR(-EOPNOTSUPP))
#endif
