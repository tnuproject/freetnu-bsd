#ifndef _LX_LINUX_UDP_H
#define _LX_LINUX_UDP_H
#include <linux/types.h>
#include <linux/skbuff.h>
struct udphdr { __be16 source, dest, len; __sum16 check; };
#define udp_hdr(s)	((struct udphdr *)skb_transport_header(s))
#endif
