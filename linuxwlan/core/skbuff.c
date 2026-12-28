/*
 * Buffers for packets. Their memory comes in pages from the arena below
 * 4 GiB, and what is given back is kept for the next ones.
 */
#include "../include/lx.h"
#include <linux/skbuff.h>
#include <net/page_pool/helpers.h>
#include <linux/netdevice.h>
#include <linux/etherdevice.h>
#include <freetnu.h>

#define NKINDS	6
static const struct { unsigned int size, pages, keep; } kinds[NKINDS] = {
	{ 2048, 1, 256 }, { 4096, 1, 256 }, { 8192, 2, 64 }, { 12288, 3, 64 }, { 16384, 4, 32 }, { 36864, 9, 8 },
};
static struct { void *first; unsigned int n; } kept[NKINDS];

static void *
data_get(unsigned int n, int *kind)
{
	void *p;
	int k;

	for (k = 0; k < NKINDS && kinds[k].size < n; k++)
		;
	*kind = k;
	if (k == NKINDS) {
		/* more than any packet has: by its pages */
		*kind = NKINDS + atop(round_page(n));
		return (freetnu_low_alloc(atop(round_page(n)), 1));
	}
	if ((p = kept[k].first) != NULL) {
		kept[k].first = *(void **)p;
		kept[k].n--;
		return (p);
	}
	p = freetnu_low_alloc(kinds[k].pages, 1);
	if (p != NULL && k == 0) {	/* two in a page */
		*(void **)((char *)p + 2048) = kept[0].first;
		kept[0].first = (char *)p + 2048;
		kept[0].n++;
	}
	return (p);
}

static void
data_put(void *p, int k)
{
	if (k >= NKINDS) {
		freetnu_low_free(p, k - NKINDS);
		return;
	}
	/* (halves of pages are never given back) */
	if (k != 0 && kept[k].n >= kinds[k].keep) {
		freetnu_low_free(p, kinds[k].pages);
		return;
	}
	*(void **)p = kept[k].first;
	kept[k].first = p;
	kept[k].n++;
}

/* Memory by itself: the kind of it is written before it. */
#define FRAG_HEAD	64
#define FRAG_MAGIC	0x66726167

void *
lx_frag_alloc(unsigned int n)
{
	int kind;
	int *p = data_get(n + FRAG_HEAD, &kind);

	if (p == NULL)
		return (NULL);
	p[0] = kind;
	p[1] = FRAG_MAGIC;
	return ((char *)p + FRAG_HEAD);
}

void
lx_frag_free(void *v)
{
	int *p = (int *)((char *)v - FRAG_HEAD);

	if (v == NULL)
		return;
	if (((vaddr_t)v & PAGE_MASK) == 0) {
		lx_page_put(v);		/* (a page of core/page.c) */
		return;
	}
	KASSERT(p[1] == FRAG_MAGIC);
	p[1] = 0;
	data_put(p, p[0]);
}

#define KIND_FRAG	-1	/* the data is from lx_frag_alloc() */

static struct sk_buff *
skb_new(void)
{
	struct sk_buff *s = kzalloc(sizeof(*s), GFP_ATOMIC);

	if (s != NULL)
		refcount_set(&s->users, 1);
	return (s);
}

struct sk_buff *
alloc_skb(unsigned int n, gfp_t f)
{
	struct sk_buff *s = skb_new();

	if (s == NULL)
		return (NULL);
	if ((s->mem = data_get(max(n, 256U), &s->kind)) == NULL) {
		kfree(s);
		return (NULL);
	}
	s->head = s->data = s->mem;
	s->end = s->kind < NKINDS ? kinds[s->kind].size : ptoa(s->kind - NKINDS);
	s->truesize = s->end + sizeof(*s);
	return (s);
}

struct sk_buff *
lx_dev_alloc_skb(unsigned int n)
{
	struct sk_buff *s = alloc_skb(n + NET_SKB_PAD, GFP_ATOMIC);

	if (s != NULL)
		skb_reserve(s, NET_SKB_PAD);
	return (s);
}

struct sk_buff *
build_skb(void *p, unsigned int n)
{
	struct sk_buff *s = skb_new();

	if (s == NULL)
		return (NULL);
	s->mem = s->head = s->data = p;
	s->kind = KIND_FRAG;
	s->end = n;
	s->truesize = n + sizeof(*s);
	return (s);
}

static void
skb_mem_free(struct sk_buff *s)
{
	if (s->kind == KIND_FRAG)
		lx_frag_free(s->mem);
	else
		data_put(s->mem, s->kind);
}

void
kfree_skb(struct sk_buff *s)
{
	struct sk_buff *f, *n;
	int i;

	if (s == NULL || !refcount_dec_and_test(&s->users))
		return;
	for (i = 0; i < s->shinfo.nr_frags; i++)
		lx_frag_free(s->shinfo.frags[i].va);
	for (f = s->shinfo.frag_list; f != NULL; f = n) {
		n = f->next;
		kfree_skb(f);
	}
	skb_mem_free(s);
	kfree(s);
}

int
skb_copy_bits(const struct sk_buff *s, int off, void *to, int n)
{
	const struct skb_shared_info *si = &s->shinfo;
	const struct sk_buff *f;
	char *t = to;
	int have, i;

	if (off < 0 || n < 0 || off + n > (int)s->len)
		return (-EFAULT);
	have = (int)skb_headlen(s) - off;
	if (have > 0) {
		have = min(have, n);
		memcpy(t, s->data + off, have);
		t += have; n -= have; off = 0;
	} else
		off = -have;
	for (i = 0; n > 0 && i < si->nr_frags; i++) {
		const skb_frag_t *fr = &si->frags[i];

		if (off >= (int)fr->size) {
			off -= fr->size;
			continue;
		}
		have = min((int)fr->size - off, n);
		memcpy(t, (char *)fr->va + fr->off + off, have);
		t += have; n -= have; off = 0;
	}
	for (f = si->frag_list; n > 0 && f != NULL; f = f->next) {
		if (off >= (int)f->len) {
			off -= f->len;
			continue;
		}
		have = min((int)f->len - off, n);
		if (skb_copy_bits(f, off, t, have) != 0)
			return (-EFAULT);
		t += have; n -= have; off = 0;
	}
	return (n == 0 ? 0 : -EFAULT);
}

/* Other memory for the data, of which `head' bytes come before it. */
static int
skb_move(struct sk_buff *s, unsigned int head, unsigned int room)
{
	unsigned int old = skb_headroom(s);
	unsigned char *was = s->head;
	int kind, i, d = (int)head - (int)old;
	struct sk_buff *f, *n;
	void *p;

	if ((p = data_get(head + s->len + room, &kind)) == NULL)
		return (-ENOMEM);
	if (skb_copy_bits(s, 0, (char *)p + head, s->len) != 0) {
		data_put(p, kind);
		return (-EFAULT);
	}
	/* (what drivers keep in front of the data) */
	memcpy((char *)p + head - min(head, old), was + old - min(head, old), min(head, old));
	for (i = 0; i < s->shinfo.nr_frags; i++)
		lx_frag_free(s->shinfo.frags[i].va);
	for (f = s->shinfo.frag_list; f != NULL; f = n) {
		n = f->next;
		kfree_skb(f);
	}
	s->shinfo.nr_frags = 0;
	s->shinfo.frag_list = NULL;
	skb_mem_free(s);
	s->mem = p;
	s->kind = kind;
	s->head = p;
	s->data = s->head + head;
	s->data_len = 0;
	s->tail = head + s->len;
	s->end = kind < NKINDS ? kinds[kind].size : ptoa(kind - NKINDS);
	s->mac_header += d;
	s->network_header += d;
	s->transport_header += d;
	return (0);
}

/* A copy with so much room before it. */
struct sk_buff *
skb_realloc_headroom(struct sk_buff *o, unsigned int head)
{
	struct sk_buff *s = skb_copy(o, GFP_ATOMIC);

	if (s != NULL && skb_headroom(s) < head && pskb_expand_head(s, head - skb_headroom(s), 0, GFP_ATOMIC) != 0) {
		kfree_skb(s);
		return (NULL);
	}
	return (s);
}

int
pskb_expand_head(struct sk_buff *s, int head, int tail, gfp_t f)
{
	return (skb_move(s, skb_headroom(s) + head, max(0, (int)(s->end - s->tail)) + tail));
}

int
skb_linearize(struct sk_buff *s)
{
	return (skb_is_nonlinear(s) ? skb_move(s, skb_headroom(s), 0) : 0);
}

struct sk_buff *
skb_copy(const struct sk_buff *o, gfp_t f)
{
	unsigned int head = skb_headroom(o);
	struct sk_buff *s = alloc_skb(head + o->len + max(0, (int)(o->end - o->tail)), f);

	if (s == NULL)
		return (NULL);
	skb_reserve(s, head);
	if (skb_copy_bits(o, 0, skb_put(s, o->len), o->len) != 0) {
		kfree_skb(s);
		return (NULL);
	}
	memcpy(s->head, o->head, head);
	memcpy(s->cb, o->cb, sizeof(s->cb));
	s->dev = o->dev;
	s->mac_len = o->mac_len;
	s->queue_mapping = o->queue_mapping;
	s->priority = o->priority;
	s->hash = o->hash;
	s->protocol = o->protocol;
	s->ip_summed = o->ip_summed;
	s->pkt_type = o->pkt_type;
	s->mac_header = o->mac_header;
	s->network_header = o->network_header;
	s->transport_header = o->transport_header;
	return (s);
}

/* `pg' is what skb_frag_page() or page_frag_alloc() gave. */
void
skb_add_rx_frag(struct sk_buff *s, int i, struct vm_page *pg, int off, int n, unsigned int truesize)
{
	skb_frag_t *f = &s->shinfo.frags[i];

	KASSERT(i < MAX_SKB_FRAGS);
	f->va = pg;
	f->off = off;
	f->size = n;
	s->shinfo.nr_frags = i + 1;
	s->len += n;
	s->data_len += n;
	s->truesize += truesize;
}

/* ---- queues; nothing interrupts these ---- */

void skb_queue_tail(struct sk_buff_head *q, struct sk_buff *s) { __skb_queue_tail(q, s); }
void skb_queue_head(struct sk_buff_head *q, struct sk_buff *s) { __skb_queue_head(q, s); }
struct sk_buff *skb_dequeue(struct sk_buff_head *q) { return (__skb_dequeue(q)); }
struct sk_buff *skb_dequeue_tail(struct sk_buff_head *q) { return (__skb_dequeue_tail(q)); }
void skb_unlink(struct sk_buff *s, struct sk_buff_head *q) { __skb_unlink(s, q); }
void skb_queue_purge(struct sk_buff_head *q) { __skb_queue_purge(q); }
void skb_queue_splice_tail_init(struct sk_buff_head *f, struct sk_buff_head *q) { __skb_queue_splice_tail_init(f, q); }

const unsigned char rfc1042_header[6] __aligned(2) = { 0xaa, 0xaa, 0x03, 0x00, 0x00, 0x00 };
const unsigned char bridge_tunnel_header[6] __aligned(2) = { 0xaa, 0xaa, 0x03, 0x00, 0x00, 0xf8 };

struct page_pool *
page_pool_create(const struct page_pool_params *p)
{
	struct page_pool *q = kzalloc(sizeof(*q), GFP_KERNEL);

	if (q == NULL)
		return (ERR_PTR(-ENOMEM));
	q->p = *p;
	return (q);
}

void page_pool_destroy(struct page_pool *q) { kfree(q); }
