/*
 * Memory that devices read and write. A device's address is the physical
 * one; most of these cards address 32 bits. Memory for them comes from the
 * arena below 4 GiB; of other memory a stand-in is made there.
 */
#include "../include/lx.h"
#include <linux/dma-mapping.h>
#include <uvm/uvm_extern.h>
#include <freetnu.h>

struct standin {
	struct standin	*next;
	void		*orig, *low;
	uint64_t	 pa;
	size_t		 size;
	int		 dir;
};
static struct standin *standins;

#define PAGES(n)	(atop(round_page(n)))

void *
dma_alloc_coherent(struct device *d, size_t n, dma_addr_t *pa, gfp_t f)
{
	size_t pages = PAGES(n), align;
	void *p;

	/* (Linux aligns such memory to its size) */
	for (align = 1; align < pages && align < 64; align <<= 1)
		;
	if ((p = freetnu_low_alloc(pages, align)) == NULL && (p = freetnu_low_alloc(pages, 1)) == NULL)
		return (NULL);
	memset(p, 0, ptoa(pages));
	*pa = freetnu_vtophys(p);
	return (p);
}

void
dma_free_coherent(struct device *d, size_t n, void *p, dma_addr_t pa)
{
	if (p != NULL)
		freetnu_low_free(p, PAGES(n));
}

struct dmam { void *p; size_t n; };
static void
dmam_undo(void *a)
{
	struct dmam *m = a;

	dma_free_coherent(NULL, m->n, m->p, 0);
	kfree(m);
}

void *
dmam_alloc_coherent(struct device *d, size_t n, dma_addr_t *pa, gfp_t f)
{
	struct dmam *m = kzalloc(sizeof(*m), GFP_KERNEL);

	if (m == NULL)
		return (NULL);
	m->n = n;
	if ((m->p = dma_alloc_coherent(d, n, pa, f)) == NULL) {
		kfree(m);
		return (NULL);
	}
	return (lx_devm_add(d, m, dmam_undo) == 0 ? m->p : NULL);
}

/* Can the device use it as it is? */
static int
reachable(struct device *d, void *p, size_t n, uint64_t *pa)
{
	uint64_t mask = d != NULL && lx_device(d)->dma_mask != 0 ? lx_device(d)->dma_mask : 0xffffffffULL;
	uint64_t a, first = freetnu_vtophys(p);
	vaddr_t va;

	*pa = first;
	if (first == 0 || first + n - 1 > mask)
		return (0);
	for (va = trunc_page((vaddr_t)p) + PAGE_SIZE; va < (vaddr_t)p + n; va += PAGE_SIZE) {
		a = freetnu_vtophys((void *)va);
		if (a != first + (va - (vaddr_t)p))
			return (0);
	}
	return (1);
}

dma_addr_t
dma_map_single(struct device *d, void *p, size_t n, enum dma_data_direction dir)
{
	struct standin *s;
	uint64_t pa;

	if (p == NULL || n == 0)
		return (DMA_MAPPING_ERROR);
	if (reachable(d, p, n, &pa)) {
		membar_sync();
		return (pa);
	}
	if ((s = malloc(sizeof(*s), M_DEVBUF, M_NOWAIT)) == NULL)
		return (DMA_MAPPING_ERROR);
	if ((s->low = freetnu_low_alloc(PAGES(n), 1)) == NULL) {
		free(s, M_DEVBUF, sizeof(*s));
		return (DMA_MAPPING_ERROR);
	}
	s->orig = p;
	s->size = n;
	s->dir = dir;
	s->pa = freetnu_vtophys(s->low);
	/* (also what is only read: part of it may stay as it was) */
	memcpy(s->low, p, n);
	s->next = standins;
	standins = s;
	membar_sync();
	return (s->pa);
}

static struct standin **
standin_of(dma_addr_t pa)
{
	struct standin **q;

	for (q = &standins; *q != NULL; q = &(*q)->next)
		if (pa >= (*q)->pa && pa < (*q)->pa + (*q)->size)
			return (q);
	return (NULL);
}

void
dma_sync_single_for_cpu(struct device *d, dma_addr_t pa, size_t n, enum dma_data_direction dir)
{
	struct standin **q;

	membar_sync();
	if (standins == NULL || dir == DMA_TO_DEVICE || (q = standin_of(pa)) == NULL)
		return;
	memcpy((char *)(*q)->orig + (pa - (*q)->pa), (char *)(*q)->low + (pa - (*q)->pa), min(n, (*q)->pa + (*q)->size - pa));
}

void
dma_sync_single_for_device(struct device *d, dma_addr_t pa, size_t n, enum dma_data_direction dir)
{
	struct standin **q;

	if (standins != NULL && dir != DMA_FROM_DEVICE && (q = standin_of(pa)) != NULL)
		memcpy((char *)(*q)->low + (pa - (*q)->pa), (char *)(*q)->orig + (pa - (*q)->pa), min(n, (*q)->pa + (*q)->size - pa));
	membar_sync();
}

void
dma_unmap_single(struct device *d, dma_addr_t pa, size_t n, enum dma_data_direction dir)
{
	struct standin **q, *s;

	dma_sync_single_for_cpu(d, pa, n, dir);
	if (standins == NULL || (q = standin_of(pa)) == NULL)
		return;
	s = *q;
	*q = s->next;
	freetnu_low_free(s->low, PAGES(s->size));
	free(s, M_DEVBUF, sizeof(*s));
}
