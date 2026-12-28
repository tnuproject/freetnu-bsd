/*
 * Memory that the card reads and writes, as FreeBSD's drivers ask for it.
 * Everything the kernel has is mapped where its physical address says, and a
 * card sees physical addresses.
 */
#define FB_CORE
#include "../include/fb.h"
#include <uvm/uvm_extern.h>
#include <freetnu.h>

#define PAGES(n)	(atop(round_page((n) == 0 ? 1 : (n))))
#define LOW		0xffffffffULL

int
fb_dma_tag_create(struct fb_dma_tag *up, uint64_t align, uint64_t boundary, uint64_t low, uint64_t maxsize, uint64_t nseg, uint64_t maxseg, uint64_t flags, struct fb_dma_tag **out)
{
	struct fb_dma_tag *t = malloc(sizeof(*t), M_DEVBUF, M_NOWAIT | M_ZERO);

	*out = NULL;
	if (t == NULL)
		return (ENOMEM);
	t->align = MAX(align, 1);
	t->boundary = boundary;
	t->low = low;
	t->maxsize = maxsize;
	t->maxseg = maxseg;
	t->nseg = (int)MIN(MAX(nseg, 1), 1024);
	if (up != NULL) {
		t->low = MIN(t->low, up->low);
		if (up->boundary != 0 && (t->boundary == 0 || up->boundary < t->boundary))
			t->boundary = up->boundary;
	}
	t->dmat = &pci_bus_dma_tag;
	*out = t;
	return (0);
}

int
fb_dma_tag_destroy(struct fb_dma_tag *t)
{
	if (t != NULL)
		free(t, M_DEVBUF, sizeof(*t));
	return (0);
}

int
fb_dmamap_create(struct fb_dma_tag *t, int flags, struct fb_dma_map **out)
{
	struct fb_dma_map *m = malloc(sizeof(*m), M_DEVBUF, M_NOWAIT | M_ZERO);
	int e;

	*out = NULL;
	if (m == NULL)
		return (ENOMEM);
	e = bus_dmamap_create(t->dmat, MIN(t->maxsize, 0x7fffffff), t->nseg, MIN(t->maxseg, 0x7fffffff), t->boundary, BUS_DMA_NOWAIT | (t->low > LOW ? BUS_DMA_64BIT : 0), &m->m);
	if (e != 0) {
		free(m, M_DEVBUF, sizeof(*m));
		return (e);
	}
	*out = m;
	return (0);
}

int
fb_dmamap_destroy(struct fb_dma_tag *t, struct fb_dma_map *m)
{
	if (m == NULL)
		return (0);
	if (m->m != NULL) {
		if (m->loaded)
			bus_dmamap_unload(t->dmat, m->m);
		bus_dmamap_destroy(t->dmat, m->m);
	}
	free(m, M_DEVBUF, sizeof(*m));
	return (0);
}

uint64_t fb_vtophys(const void *p) { return (freetnu_vtophys(p)); }

/* Memory in one piece, zeroed; `align' bytes, `high' the last address. */
void *
fb_contigmalloc(size_t n, int flags, uint64_t low, uint64_t high, u_long align, uint64_t boundary)
{
	size_t pages = PAGES(n), a = MAX(PAGES(align), 1);
	uint64_t pa = 0;
	void *p = NULL;

	/* (a piece that is aligned to its size, rounded up, crosses no boundary) */
	if (boundary != 0)
		while (a < pages)
			a <<= 1;
	if (high > LOW && (pa = freetnu_contig_alloc(pages, a, high)) != 0)
		p = freetnu_phystov(pa);
	if (p == NULL)
		p = freetnu_low_alloc(pages, a);
	if (p != NULL)
		memset(p, 0, ptoa(pages));
	return (p);
}

void
fb_contigfree(void *p, size_t n)
{
	if (p != NULL && !freetnu_contig_free(freetnu_vtophys(p), PAGES(n)))
		freetnu_low_free(p, PAGES(n));
}

int
fb_dmamem_alloc(struct fb_dma_tag *t, void **va, int flags, struct fb_dma_map **out)
{
	struct fb_dma_map *m = malloc(sizeof(*m), M_DEVBUF, M_NOWAIT | M_ZERO);

	*va = NULL;
	*out = NULL;
	if (m == NULL)
		return (ENOMEM);
	m->size = t->maxsize;
	m->va = fb_contigmalloc(t->maxsize, 0, 0, t->low, t->align, t->boundary);
	if (m->va == NULL) {
		free(m, M_DEVBUF, sizeof(*m));
		return (ENOMEM);
	}
	*va = m->va;
	*out = m;
	return (0);
}

void
fb_dmamem_free(struct fb_dma_tag *t, void *va, struct fb_dma_map *m)
{
	if (va == NULL)
		return;
	fb_contigfree(va, m != NULL && m->va == va ? m->size : t->maxsize);
	if (m != NULL)
		free(m, M_DEVBUF, sizeof(*m));
}

int
fb_dmamap_load(struct fb_dma_tag *t, struct fb_dma_map *m, void *p, uint64_t n, fb_dma_cb *f, void *arg, int flags)
{
	int e;

	if (m->va != NULL) {		/* from fb_dmamem_alloc(): in one piece */
		m->seg.ds_addr = freetnu_vtophys(p);
		m->seg.ds_len = n;
		m->loaded = 1;
		(*f)(arg, &m->seg, 1, 0);
		return (0);
	}
	if (m->loaded)
		bus_dmamap_unload(t->dmat, m->m);
	m->loaded = 0;
	e = bus_dmamap_load(t->dmat, m->m, p, n, NULL, BUS_DMA_NOWAIT);
	if (e != 0) {
		(*f)(arg, NULL, 0, e);
		return (e);
	}
	m->loaded = 1;
	(*f)(arg, m->m->dm_segs, m->m->dm_nsegs, 0);
	return (0);
}

int
fb_dmamap_load_mbuf_sg(struct fb_dma_tag *t, struct fb_dma_map *m, struct mbuf *b, bus_dma_segment_t *segs, int *n, int flags)
{
	int e, i;

	if (m->loaded)
		bus_dmamap_unload(t->dmat, m->m);
	m->loaded = 0;
	e = bus_dmamap_load_mbuf(t->dmat, m->m, b, BUS_DMA_NOWAIT);
	if (e != 0) {
		*n = 0;
		return (e);
	}
	m->loaded = 1;
	for (i = 0; i < m->m->dm_nsegs; i++)
		segs[i] = m->m->dm_segs[i];
	*n = m->m->dm_nsegs;
	return (0);
}

int
fb_dmamap_load_mbuf(struct fb_dma_tag *t, struct fb_dma_map *m, struct mbuf *b, fb_dma_cb2 *f, void *arg, int flags)
{
	int e;

	if (m->loaded)
		bus_dmamap_unload(t->dmat, m->m);
	m->loaded = 0;
	if ((e = bus_dmamap_load_mbuf(t->dmat, m->m, b, BUS_DMA_NOWAIT)) == 0)
		m->loaded = 1;
	(*f)(arg, m->m->dm_segs, e == 0 ? m->m->dm_nsegs : 0, b->m_pkthdr.len, e);
	return (e);
}

void
fb_dmamap_unload(struct fb_dma_tag *t, struct fb_dma_map *m)
{
	if (m == NULL || !m->loaded)
		return;
	m->loaded = 0;
	if (m->va == NULL)
		bus_dmamap_unload(t->dmat, m->m);
}

void
fb_dmamap_sync(struct fb_dma_tag *t, struct fb_dma_map *m, int ops)
{
	if (m != NULL && m->va == NULL && m->loaded)
		bus_dmamap_sync(t->dmat, m->m, 0, m->m->dm_mapsize, ops);
	else
		membar_sync();
}

/* ---- the rest of memory ---- */

void *
fb_malloc(size_t n, int flags)
{
	return (malloc(MAX(n, 1), M_DEVBUF, flags));
}

void
fb_free(void *p)
{
	if (p != NULL)
		free(p, M_DEVBUF, 0);
}

void *
fb_realloc(void *p, size_t n, int flags)
{
	void *q = malloc(MAX(n, 1), M_DEVBUF, flags);

	if (q == NULL || p == NULL)
		return (q);
	memcpy(q, p, MIN(n, freetnu_malloc_size(p)));
	free(p, M_DEVBUF, 0);
	return (q);
}

const uint8_t *
fb_firmware(const char *name, size_t *n)
{
	u_char *b;

	return (loadfirmware(name, &b, n) == 0 ? b : NULL);
}

/* ---- pieces of one size ---- */

#define SLAB	(64 * 1024)

/* A driver asks for a handful of sizes, always the same: they are never given up. */
struct fb_zone *
fb_zone_of(int size)
{
	static struct fb_zone zones[8];
	struct fb_zone *z;

	for (z = zones; z < &zones[nitems(zones)]; z++) {
		if (z->size == size)
			return (z);
		if (z->size == 0) {
			mtx_init(&z->mx, IPL_NET);
			z->size = size;
			return (z);
		}
	}
	panic("fb_zone_of: %d", size);
}

/* What comes back is kept for the next: a card that receives turns over the same ones. */
void *
fb_zone_get(struct fb_zone *z)
{
	size_t n = MAX(SLAB, round_page(z->size));
	void **p;
	char *slab;
	int i;

	mtx_enter(&z->mx);
	if ((p = z->free) != NULL) {
		z->free = *p;
		z->have--;
	}
	mtx_leave(&z->mx);
	if (p != NULL)
		return (p);
	if ((slab = fb_contigmalloc(n, M_NOWAIT, 0, ~0ULL, PAGE_SIZE, 0)) == NULL)
		return (NULL);
	for (i = 1; i < n / z->size; i++)
		fb_zone_put(z, slab + i * z->size);
	return (slab);
}

void
fb_zone_put(struct fb_zone *z, void *p)
{
	mtx_enter(&z->mx);
	*(void **)p = z->free;
	z->free = p;
	z->have++;
	mtx_leave(&z->mx);
}

/*
 * The pieces of memory that the `n' bytes at `p' are in, after the `have' ones
 * that are at `s' already (s may be NULL: they are only counted, and nothing
 * is known of what came before). Returns how many there are then, -1 if there
 * is no room for them.
 */
int
fb_sglist_add(struct sglist_seg *s, int have, int max, const void *p, size_t n)
{
	const char *c = p;
	uint64_t pa, end = have > 0 && s != NULL ? s[have - 1].ss_paddr + s[have - 1].ss_len : ~0ULL;
	size_t k;

	for (; n > 0; c += k, n -= k) {
		k = MIN(n, PAGE_SIZE - ((vaddr_t)c & PAGE_MASK));
		pa = fb_vtophys(c);
		if (pa == end) {
			if (s != NULL)
				s[have - 1].ss_len += k;
		} else {
			if (have == max)
				return (-1);
			if (s != NULL) {
				s[have].ss_paddr = pa;
				s[have].ss_len = k;
			}
			have++;
		}
		end = pa + k;
	}
	return (have);
}

/* ---- rings of pointers ---- */

struct fb_ring *
fb_ring_alloc(int n)
{
	struct fb_ring *r = malloc(sizeof(*r) + n * sizeof(void *), M_DEVBUF, M_NOWAIT | M_ZERO);

	if (r != NULL) {
		mtx_init(&r->mx, IPL_HIGH);
		r->size = n;
	}
	return (r);
}

int
fb_ring_put(struct fb_ring *r, void *p)
{
	int e = ENOBUFS;

	mtx_enter(&r->mx);
	if ((r->head + 1) % r->size != r->tail) {
		r->slot[r->head] = p;
		r->head = (r->head + 1) % r->size;
		e = 0;
	} else
		r->br_drops++;
	mtx_leave(&r->mx);
	return (e);
}

void *fb_ring_peek(struct fb_ring *r) { return (r->head == r->tail ? NULL : r->slot[r->tail]); }
void fb_ring_putback(struct fb_ring *r, void *p) { r->slot[r->tail] = p; }
int fb_ring_count(struct fb_ring *r) { return ((r->head - r->tail + r->size) % r->size); }

void
fb_ring_advance(struct fb_ring *r)
{
	mtx_enter(&r->mx);
	if (r->head != r->tail)
		r->tail = (r->tail + 1) % r->size;
	mtx_leave(&r->mx);
}

void *
fb_ring_get(struct fb_ring *r)
{
	void *p = fb_ring_peek(r);

	if (p != NULL)
		fb_ring_advance(r);
	return (p);
}

void fb_ring_free(struct fb_ring *r) { if (r != NULL) free(r, M_DEVBUF, 0); }
