#ifndef _LX_LINUX_TCP_H
#define _LX_LINUX_TCP_H
#include <linux/types.h>
#include <linux/skbuff.h>
struct tcphdr { __be16 source, dest; __be32 seq, ack_seq; __u8 res1:4, doff:4, flags; __be16 window; __sum16 check; __be16 urg_ptr; };
#define tcp_hdr(s)	((struct tcphdr *)skb_transport_header(s))
#define tcp_hdrlen(s)	(tcp_hdr(s)->doff * 4)
#endif
