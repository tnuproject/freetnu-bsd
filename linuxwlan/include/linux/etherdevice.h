#ifndef _LINUX_ETHERDEVICE_H
#define _LINUX_ETHERDEVICE_H

#include <linux/if_ether.h>
#include <linux/netdevice.h>
#include <linux/random.h>
#include <linux/skbuff.h>

static inline bool is_zero_ether_addr(const u8 *a) { return ((a[0] | a[1] | a[2] | a[3] | a[4] | a[5]) == 0); }
static inline bool is_multicast_ether_addr(const u8 *a) { return (a[0] & 1); }
static inline bool is_broadcast_ether_addr(const u8 *a) { return ((a[0] & a[1] & a[2] & a[3] & a[4] & a[5]) == 0xff); }
#define is_unicast_ether_addr(a)	(!is_multicast_ether_addr(a))
#define is_local_ether_addr(a)		(((a)[0] & 2) != 0)
static inline bool is_valid_ether_addr(const u8 *a) { return (!is_multicast_ether_addr(a) && !is_zero_ether_addr(a)); }
static inline void eth_zero_addr(u8 *a) { memset(a, 0, ETH_ALEN); }
static inline void eth_broadcast_addr(u8 *a) { memset(a, 0xff, ETH_ALEN); }
static inline void eth_random_addr(u8 *a) { get_random_bytes(a, ETH_ALEN); a[0] = (a[0] & 0xfe) | 2; }
#define random_ether_addr(a)		eth_random_addr(a)
static inline void ether_addr_copy(u8 *d, const u8 *s) { memcpy(d, s, ETH_ALEN); }
static inline bool ether_addr_equal(const u8 *a, const u8 *b) { return (memcmp(a, b, ETH_ALEN) == 0); }
#define ether_addr_equal_64bits(a, b)	ether_addr_equal(a, b)
#define ether_addr_equal_unaligned(a, b) ether_addr_equal(a, b)
static inline u64 ether_addr_to_u64(const u8 *a) { u64 v = 0; int i; for (i = 0; i < ETH_ALEN; i++) v = v << 8 | a[i]; return (v); }
static inline void u64_to_ether_addr(u64 v, u8 *a) { int i; for (i = ETH_ALEN - 1; i >= 0; i--) { a[i] = v & 0xff; v >>= 8; } }
static inline void eth_addr_add(u8 *a, long n) { u64_to_ether_addr(ether_addr_to_u64(a) + n, a); }
#define device_get_ethdev_address(d, n)	(-ENOENT)
#define eth_skb_pad(s)			0
#define eth_type_trans(s, d)		0
#define eth_proto_is_802_3(p)		(ntohs(p) >= ETH_P_802_3_MIN)
#define eth_get_headlen(d, p, n)	(n)

#endif
