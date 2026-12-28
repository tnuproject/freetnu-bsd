#ifndef _LX_NET_IPV6_H
#define _LX_NET_IPV6_H
#include <netinet/in.h>
#include <linux/types.h>
struct ipv6hdr { __u8 priority:4, version:4; __u8 flow_lbl[3]; __be16 payload_len; __u8 nexthdr, hop_limit; struct in6_addr saddr, daddr; };
struct ipv6_opt_hdr { __u8 nexthdr, hdrlen; };
#define ipv6_optlen(p)	(((p)->hdrlen + 1) << 3)
#define NEXTHDR_HOP	0
#define NEXTHDR_ROUTING	43
#define NEXTHDR_FRAGMENT 44
#define NEXTHDR_AUTH	51
#define NEXTHDR_NONE	59
#define NEXTHDR_DEST	60
static inline bool
ipv6_ext_hdr(__u8 n)
{
	return (n == NEXTHDR_HOP || n == NEXTHDR_ROUTING || n == NEXTHDR_FRAGMENT || n == NEXTHDR_AUTH || n == NEXTHDR_NONE || n == NEXTHDR_DEST);
}
#endif
