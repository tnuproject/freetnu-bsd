/* (see net/gso.h: what is compiled with this never runs) */
#ifndef _LX_NET_TSO_H
#define _LX_NET_TSO_H
#include <net/gso.h>
#include <linux/ip.h>
#include <linux/tcp.h>
struct tso_t { int size; void *data; };
#define tso_start(s, t)			((void)((t)->size = 0), 0)
#define tso_build_hdr(s, h, t, n, l)	do { } while (0)
#define tso_build_data(s, t, n)		do { } while (0)
#endif
