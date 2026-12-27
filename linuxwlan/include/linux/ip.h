#ifndef _LX_LINUX_IP_H
#define _LX_LINUX_IP_H
#include <linux/types.h>
#include <linux/skbuff.h>
struct iphdr { __u8 ihl:4, version:4; __u8 tos; __be16 tot_len, id, frag_off; __u8 ttl, protocol; __sum16 check; __be32 saddr, daddr; };
#define ip_hdr(s)	((struct iphdr *)skb_network_header(s))
#endif
