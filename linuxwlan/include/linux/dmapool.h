/* Pieces of one size that a device reads or writes: each has pages of its own. */
#ifndef _LX_LINUX_DMAPOOL_H
#define _LX_LINUX_DMAPOOL_H
#include <linux/device.h>
#include <linux/dma-mapping.h>
struct dma_pool { struct device *dev; size_t size; };
static inline struct dma_pool *
lx_dma_pool(struct dma_pool *p, struct device *d, size_t n)
{
	if (p != NULL) {
		p->dev = d;
		p->size = n;
	}
	return (p);
}
#define dma_pool_create(n, d, s, a, b)	lx_dma_pool(kzalloc(sizeof(struct dma_pool), GFP_KERNEL), d, s)
#define dmam_pool_create(n, d, s, a, b)	lx_dma_pool(devm_kzalloc(d, sizeof(struct dma_pool), GFP_KERNEL), d, s)
#define dma_pool_destroy(p)		kfree(p)
#define dma_pool_alloc(p, g, a)		dma_alloc_coherent((p)->dev, (p)->size, a, g)
#define dma_pool_zalloc(p, g, a)	dma_alloc_coherent((p)->dev, (p)->size, a, g)
#define dma_pool_free(p, v, a)		dma_free_coherent((p)->dev, (p)->size, v, a)
#endif
