/*
 * Linux's buffers for packets, as far as wireless drivers use them. The
 * data of one is contiguous and below 4 GiB (core/skbuff.c), so any device
 * can be given its address.
 */
#ifndef _LINUX_SKBUFF_H
#define _LINUX_SKBUFF_H

#include <linux/kernel.h>
#include <linux/types.h>
#include <linux/list.h>
#include <linux/gfp.h>
#include <linux/spinlock.h>
#include <linux/ktime.h>
#include <linux/atomic.h>
#include <linux/dma-mapping.h>
#include <linux/if_ether.h>

typedef u64 netdev_features_t;
struct net_device;
struct sk_buff;

#define NET_SKB_PAD		64
#define NET_IP_ALIGN		0
#define SMP_CACHE_BYTES		64
#ifndef L1_CACHE_BYTES
#define L1_CACHE_BYTES		64
#endif
#define SKB_DATA_ALIGN(n)	roundup2(n, 64)
#define SKB_WITH_OVERHEAD(n)	((n) - SKB_DATA_ALIGN(sizeof(struct skb_shared_info)))
#define MAX_SKB_FRAGS		17

enum { CHECKSUM_NONE, CHECKSUM_UNNECESSARY, CHECKSUM_COMPLETE, CHECKSUM_PARTIAL };
enum { PACKET_HOST, PACKET_BROADCAST, PACKET_MULTICAST, PACKET_OTHERHOST };
enum { SKB_GSO_TCPV4 = 1, SKB_GSO_TCPV6 = 16 };

struct sk_buff_head {
	struct_group_tagged(sk_buff_list, list,
		struct sk_buff	*next;
		struct sk_buff	*prev;
	);
	__u32		 qlen;
	spinlock_t	 lock;
};

typedef struct skb_frag {
	void		*va;		/* from page_frag_alloc and its like */
	unsigned int	 off, size;
} skb_frag_t;

struct skb_shared_hwtstamps { ktime_t hwtstamp; };
struct skb_shared_info {
	__u8		 nr_frags;
	unsigned short	 gso_size, gso_segs;
	unsigned int	 gso_type;
	struct sk_buff	*frag_list;
	struct skb_shared_hwtstamps hwtstamps;
	skb_frag_t	 frags[MAX_SKB_FRAGS];
};

struct sk_buff {
	union {
		struct { struct sk_buff *next, *prev; };
		struct list_head list;
	};
	struct net_device *dev;
	void		*sk;
	char		 cb[96] __aligned(8);	/* (Linux: 48; what mac80211 keeps here is larger with us) */
	unsigned int	 len, data_len;
	__u16		 mac_len, queue_mapping;
	__u32		 priority, hash;
	__be16		 protocol;
	__u8		 ip_summed, pkt_type, cloned;
	__wsum		 csum;
	__u16		 mac_header, network_header, transport_header;
	unsigned char	*head, *data;
	unsigned int	 tail, end;	/* from head */
	unsigned int	 truesize;
	refcount_t	 users;
	struct skb_shared_info shinfo;
	void		*mem;		/* what `head' is in (core/skbuff.c) */
	int		 kind;
};
#define skb_shinfo(s)		(&(s)->shinfo)
#define skb_hwtstamps(s)	(&(s)->shinfo.hwtstamps)

struct sk_buff	*alloc_skb(unsigned int, gfp_t);
struct sk_buff	*lx_dev_alloc_skb(unsigned int);
struct sk_buff	*build_skb(void *, unsigned int);
void		 kfree_skb(struct sk_buff *);
struct sk_buff	*skb_copy(const struct sk_buff *, gfp_t);
struct sk_buff	*skb_realloc_headroom(struct sk_buff *, unsigned int);
#define skb_copy_from_linear_data(s, to, n)	memcpy(to, (s)->data, n)
int		 pskb_expand_head(struct sk_buff *, int, int, gfp_t);
int		 skb_linearize(struct sk_buff *);
void		 skb_add_rx_frag(struct sk_buff *, int, struct vm_page *, int, int, unsigned int);
int		 skb_copy_bits(const struct sk_buff *, int, void *, int);
void		 skb_queue_tail(struct sk_buff_head *, struct sk_buff *);
void		 skb_queue_head(struct sk_buff_head *, struct sk_buff *);
struct sk_buff	*skb_dequeue(struct sk_buff_head *);
struct sk_buff	*skb_dequeue_tail(struct sk_buff_head *);
void		 skb_unlink(struct sk_buff *, struct sk_buff_head *);
void		 skb_queue_purge(struct sk_buff_head *);
void		 skb_queue_splice_tail_init(struct sk_buff_head *, struct sk_buff_head *);
#define dev_alloc_skb(n)		lx_dev_alloc_skb(n)
#define __dev_alloc_skb(n, g)		lx_dev_alloc_skb(n)
#define netdev_alloc_skb(d, n)		lx_dev_alloc_skb(n)
#define netdev_alloc_skb_ip_align(d, n)	lx_dev_alloc_skb(n)
#define __netdev_alloc_skb(d, n, g)	lx_dev_alloc_skb(n)
#define __netdev_alloc_skb_ip_align(d, n, g) lx_dev_alloc_skb(n)
#define napi_alloc_skb(n, l)		lx_dev_alloc_skb(l)
#define napi_build_skb(p, n)		build_skb(p, n)
#define skb_clone(s, g)			skb_copy(s, g)
#define pskb_copy(s, g)			skb_copy(s, g)
#define consume_skb(s)			kfree_skb(s)
#define __kfree_skb(s)			kfree_skb(s)
#define dev_kfree_skb(s)		kfree_skb(s)
#define dev_kfree_skb_any(s)		kfree_skb(s)
#define dev_kfree_skb_irq(s)		kfree_skb(s)
#define dev_consume_skb_any(s)		kfree_skb(s)
#define napi_consume_skb(s, n)		kfree_skb(s)
#define kfree_skb_list(s)		do { struct sk_buff *s_ = (s), *n_; for (; s_ != NULL; s_ = n_) { n_ = s_->next; kfree_skb(s_); } } while (0)
#define kfree_skb_reason(s, r)		kfree_skb(s)
#define skb_get(s)			({ refcount_inc(&(s)->users); (s); })
#define skb_shared(s)			(refcount_read(&(s)->users) != 1)
#define skb_cloned(s)			false
#define skb_header_cloned(s)		false
#define skb_orphan(s)			do { } while (0)
#define __skb_linearize(s)		skb_linearize(s)
#define csum_unfold(n)			((__wsum)(n))
#define skb_mark_for_recycle(s)		do { } while (0)
#define skb_get_queue_mapping(s)	((s)->queue_mapping)
#define skb_set_queue_mapping(s, q)	((s)->queue_mapping = (q))
#define skb_ext_reset(s)		do { } while (0)
#define skb_list_walk_safe(f, s, n)	for ((s) = (f), (n) = (s) ? (s)->next : NULL; (s); (s) = (n), (n) = (s) ? (s)->next : NULL)
#define skb_list_del_init(s)		do { (s)->prev->next = (s)->next; (s)->next->prev = (s)->prev; (s)->next = (s)->prev = NULL; } while (0)
#define skb_mark_not_on_list(s)		((s)->next = NULL)
#define skb_is_gso(s)			0
#define skb_checksum_help(s)		0
#define skb_tx_timestamp(s)		do { } while (0)

static inline bool skb_is_nonlinear(const struct sk_buff *s) { return (s->data_len != 0); }
static inline unsigned int skb_headlen(const struct sk_buff *s) { return (s->len - s->data_len); }
static inline unsigned char *skb_tail_pointer(const struct sk_buff *s) { return (s->head + s->tail); }
static inline unsigned char *skb_end_pointer(const struct sk_buff *s) { return (s->head + s->end); }
static inline unsigned int skb_headroom(const struct sk_buff *s) { return (s->data - s->head); }
static inline int skb_tailroom(const struct sk_buff *s) { return (skb_is_nonlinear(s) ? 0 : s->end - s->tail); }
static inline void skb_reset_tail_pointer(struct sk_buff *s) { s->tail = s->data - s->head; }
static inline void skb_set_tail_pointer(struct sk_buff *s, int o) { s->tail = s->data - s->head + o; }
static inline void skb_reserve(struct sk_buff *s, int n) { s->data += n; s->tail += n; }

static inline void *
skb_put(struct sk_buff *s, unsigned int n)
{
	void *p = skb_tail_pointer(s);

	KASSERT(s->tail + n <= s->end);
	s->tail += n;
	s->len += n;
	return (p);
}
#define __skb_put(s, n)		skb_put(s, n)
static inline void *skb_put_zero(struct sk_buff *s, unsigned int n) { return (memset(skb_put(s, n), 0, n)); }
static inline void *skb_put_data(struct sk_buff *s, const void *d, unsigned int n) { return (memcpy(skb_put(s, n), d, n)); }
static inline void skb_put_u8(struct sk_buff *s, u8 v) { *(u8 *)skb_put(s, 1) = v; }
#define __skb_put_zero		skb_put_zero
#define __skb_put_data		skb_put_data

static inline void *
skb_push(struct sk_buff *s, unsigned int n)
{
	KASSERT(skb_headroom(s) >= n);
	s->data -= n;
	s->len += n;
	return (s->data);
}
#define __skb_push(s, n)	skb_push(s, n)
static inline void *
skb_pull(struct sk_buff *s, unsigned int n)
{
	if (n > s->len || n > skb_headlen(s))
		return (NULL);
	s->len -= n;
	return (s->data += n);
}
#define __skb_pull(s, n)	skb_pull(s, n)
#define skb_pull_data(s, n)	({ void *d_ = (s)->data; skb_pull(s, n) ? d_ : NULL; })
static inline bool pskb_may_pull(struct sk_buff *s, unsigned int n) { return (n <= skb_headlen(s) || (n <= s->len && skb_linearize(s) == 0)); }

static inline void
__skb_set_length(struct sk_buff *s, unsigned int n)
{
	s->len = n;
	skb_set_tail_pointer(s, n);
}
static inline void
skb_trim(struct sk_buff *s, unsigned int n)
{
	if (s->len > n && !skb_is_nonlinear(s))
		__skb_set_length(s, n);
}
#define __skb_trim(s, n)	__skb_set_length(s, n)
#define ___pskb_trim(s, n)	(skb_trim(s, n), 0)
#define pskb_trim(s, n)		(skb_trim(s, n), 0)
static inline int
__skb_grow(struct sk_buff *s, unsigned int n)
{
	if (n > s->len)
		skb_put(s, n - s->len);
	return (0);
}
static inline int
__skb_pad(struct sk_buff *s, int n, bool free_on_error)
{
	if (skb_tailroom(s) < n && pskb_expand_head(s, 0, n - skb_tailroom(s), 0) != 0) {
		if (free_on_error)
			kfree_skb(s);
		return (-ENOMEM);
	}
	memset(skb_tail_pointer(s), 0, n);
	return (0);
}
#define skb_pad(s, n)		__skb_pad(s, n, true)
static inline int
skb_put_padto(struct sk_buff *s, unsigned int n)
{
	unsigned int l = s->len;

	if (l < n) {
		if (skb_pad(s, n - l) != 0)
			return (-ENOMEM);
		skb_put(s, n - l);
	}
	return (0);
}
static inline int
skb_cow_head(struct sk_buff *s, unsigned int n)
{
	return (skb_headroom(s) >= n ? 0 : pskb_expand_head(s, n - skb_headroom(s), 0, 0));
}
#define skb_cow(s, n)		skb_cow_head(s, n)

static inline void skb_reset_mac_header(struct sk_buff *s) { s->mac_header = s->data - s->head; }
static inline void skb_set_mac_header(struct sk_buff *s, int o) { s->mac_header = s->data - s->head + o; }
static inline unsigned char *skb_mac_header(const struct sk_buff *s) { return (s->head + s->mac_header); }
static inline void skb_reset_network_header(struct sk_buff *s) { s->network_header = s->data - s->head; }
static inline void skb_set_network_header(struct sk_buff *s, int o) { s->network_header = s->data - s->head + o; }
static inline unsigned char *skb_network_header(const struct sk_buff *s) { return (s->head + s->network_header); }
static inline int skb_network_offset(const struct sk_buff *s) { return (skb_network_header(s) - s->data); }
static inline void skb_reset_transport_header(struct sk_buff *s) { s->transport_header = s->data - s->head; }
static inline void skb_set_transport_header(struct sk_buff *s, int o) { s->transport_header = s->data - s->head + o; }
static inline unsigned char *skb_transport_header(const struct sk_buff *s) { return (s->head + s->transport_header); }
#define skb_reset_mac_len(s)	((s)->mac_len = (s)->network_header - (s)->mac_header)
#define skb_network_header_len(s) ((s)->transport_header - (s)->network_header)
#define eth_hdr(s)		((struct ethhdr *)skb_mac_header(s))

#define skb_frag_size(f)	((f)->size)
#define skb_frag_off(f)		((f)->off)
#define skb_frag_address(f)	((void *)((char *)(f)->va + (f)->off))
#define skb_frag_dma_map(d, f, o, n, w)	dma_map_single(d, (char *)skb_frag_address(f) + (o), n, w)
#define skb_frag_page(f)	((struct vm_page *)(f)->va)

static inline void
__skb_queue_head_init(struct sk_buff_head *q)
{
	q->next = q->prev = (struct sk_buff *)q;
	q->qlen = 0;
}
static inline void
skb_queue_head_init(struct sk_buff_head *q)
{
	spin_lock_init(&q->lock);
	__skb_queue_head_init(q);
}
static inline void
__skb_insert(struct sk_buff *s, struct sk_buff *p, struct sk_buff *n, struct sk_buff_head *q)
{
	s->next = n;
	s->prev = p;
	n->prev = s;
	p->next = s;
	q->qlen++;
}
static inline void __skb_queue_tail(struct sk_buff_head *q, struct sk_buff *s) { __skb_insert(s, q->prev, (struct sk_buff *)q, q); }
static inline void __skb_queue_head(struct sk_buff_head *q, struct sk_buff *s) { __skb_insert(s, (struct sk_buff *)q, q->next, q); }
static inline void __skb_queue_before(struct sk_buff_head *q, struct sk_buff *n, struct sk_buff *s) { __skb_insert(s, n->prev, n, q); }
static inline void __skb_queue_after(struct sk_buff_head *q, struct sk_buff *p, struct sk_buff *s) { __skb_insert(s, p, p->next, q); }
static inline void
__skb_unlink(struct sk_buff *s, struct sk_buff_head *q)
{
	q->qlen--;
	s->next->prev = s->prev;
	s->prev->next = s->next;
	s->next = s->prev = NULL;
}
static inline struct sk_buff *skb_peek(const struct sk_buff_head *q) { return (q->next == (const struct sk_buff *)q ? NULL : q->next); }
static inline struct sk_buff *skb_peek_tail(const struct sk_buff_head *q) { return (q->prev == (const struct sk_buff *)q ? NULL : q->prev); }
#define __skb_peek(q)		((q)->next)
static inline struct sk_buff *
__skb_dequeue(struct sk_buff_head *q)
{
	struct sk_buff *s = skb_peek(q);

	if (s != NULL)
		__skb_unlink(s, q);
	return (s);
}
static inline struct sk_buff *
__skb_dequeue_tail(struct sk_buff_head *q)
{
	struct sk_buff *s = skb_peek_tail(q);

	if (s != NULL)
		__skb_unlink(s, q);
	return (s);
}
static inline void
__skb_queue_purge(struct sk_buff_head *q)
{
	struct sk_buff *s;

	while ((s = __skb_dequeue(q)) != NULL)
		kfree_skb(s);
}
static inline bool skb_queue_empty(const struct sk_buff_head *q) { return (q->next == (const struct sk_buff *)q); }
#define skb_queue_empty_lockless(q) skb_queue_empty(q)
static inline __u32 skb_queue_len(const struct sk_buff_head *q) { return (q->qlen); }
#define skb_queue_len_lockless(q) skb_queue_len(q)
static inline bool skb_queue_is_last(const struct sk_buff_head *q, const struct sk_buff *s) { return (s->next == (const struct sk_buff *)q); }
static inline bool skb_queue_is_first(const struct sk_buff_head *q, const struct sk_buff *s) { return (s->prev == (const struct sk_buff *)q); }
#define skb_queue_next(q, s)	((s)->next)
#define skb_queue_prev(q, s)	((s)->prev)
static inline void
skb_queue_splice_tail(struct sk_buff_head *from, struct sk_buff_head *q)
{
	if (skb_queue_empty(from))
		return;
	from->next->prev = q->prev;
	q->prev->next = from->next;
	from->prev->next = (struct sk_buff *)q;
	q->prev = from->prev;
	q->qlen += from->qlen;
}
static inline void
__skb_queue_splice_tail_init(struct sk_buff_head *from, struct sk_buff_head *q)
{
	skb_queue_splice_tail(from, q);
	__skb_queue_head_init(from);
}
static inline void
skb_queue_splice_init(struct sk_buff_head *from, struct sk_buff_head *q)
{
	if (!skb_queue_empty(from)) {
		from->prev->next = q->next;
		q->next->prev = from->prev;
		q->next = from->next;
		from->next->prev = (struct sk_buff *)q;
		q->qlen += from->qlen;
	}
	__skb_queue_head_init(from);
}
#define skb_queue_splice(f, q)	skb_queue_splice_tail(f, q)
#define skb_queue_walk(q, s)	for ((s) = (q)->next; (s) != (struct sk_buff *)(q); (s) = (s)->next)
#define skb_queue_walk_safe(q, s, n) for ((s) = (q)->next, (n) = (s)->next; (s) != (struct sk_buff *)(q); (s) = (n), (n) = (s)->next)
#define skb_queue_reverse_walk(q, s) for ((s) = (q)->prev; (s) != (struct sk_buff *)(q); (s) = (s)->prev)
#define skb_walk_frags(s, i)	for ((i) = skb_shinfo(s)->frag_list; (i); (i) = (i)->next)

#endif
