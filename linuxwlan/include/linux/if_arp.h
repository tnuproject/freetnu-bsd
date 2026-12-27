#ifndef _LX_LINUX_IF_ARP_H
#define _LX_LINUX_IF_ARP_H
#define ARPHRD_ETHER 1
#define ARPOP_REPLY 2
struct arphdr { __be16 ar_hrd, ar_pro; unsigned char ar_hln, ar_pln; __be16 ar_op; };
#endif
