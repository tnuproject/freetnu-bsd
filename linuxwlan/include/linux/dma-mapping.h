/*
 * Memory that a device reads and writes. Its addresses are the physical
 * ones (freetnu/bus_dma.c). What a driver hands over may be anywhere: a
 * buffer the device cannot reach, or that is in pieces, gets a stand-in
 * (core/dma.c).
 */
#ifndef _LINUX_DMA_MAPPING_H
#define _LINUX_DMA_MAPPING_H

#include <linux/types.h>
#include <linux/device.h>
#include <linux/dma-direction.h>
#include <linux/err.h>

#define DMA_BIT_MASK(n)		((n) == 64 ? ~0ULL : (1ULL << (n)) - 1)
#define DMA_MAPPING_ERROR	((dma_addr_t)-1)
#define DMA_ATTR_SKIP_CPU_SYNC	(1 << 1)
#define DMA_ATTR_FORCE_CONTIGUOUS (1 << 2)

void		*dma_alloc_coherent(struct device *, size_t, dma_addr_t *, gfp_t);
void		 dma_free_coherent(struct device *, size_t, void *, dma_addr_t);
dma_addr_t	 dma_map_single(struct device *, void *, size_t, enum dma_data_direction);
void		 dma_unmap_single(struct device *, dma_addr_t, size_t, enum dma_data_direction);
void		 dma_sync_single_for_cpu(struct device *, dma_addr_t, size_t, enum dma_data_direction);
void		 dma_sync_single_for_device(struct device *, dma_addr_t, size_t, enum dma_data_direction);
void		*dmam_alloc_coherent(struct device *, size_t, dma_addr_t *, gfp_t);
#define dma_map_single_attrs(d, p, n, w, a)	dma_map_single(d, p, n, w)
#define dma_unmap_single_attrs(d, p, n, w, a)	dma_unmap_single(d, p, n, w)
#define dma_map_page(d, p, o, n, w)	dma_map_single(d, (char *)page_address(p) + (o), n, w)
#define dma_map_page_attrs(d, p, o, n, w, a) dma_map_page(d, p, o, n, w)
#define dma_unmap_page(d, a, n, w)	dma_unmap_single(d, a, n, w)
#define dma_unmap_page_attrs(d, a, n, w, x) dma_unmap_single(d, a, n, w)
#define dma_zalloc_coherent	dma_alloc_coherent
#define dmam_free_coherent(d, n, p, a) do { } while (0)
#define dma_mapping_error(d, a)	((a) == DMA_MAPPING_ERROR ? -ENOMEM : 0)

static inline int
dma_set_mask(struct device *d, u64 m)
{
	lx_device(d)->dma_mask = m;
	return (0);
}
#define dma_set_coherent_mask(d, m)		dma_set_mask(d, m)
#define dma_set_mask_and_coherent(d, m)		dma_set_mask(d, m)
#define dma_set_max_seg_size(d, n)		0
#define dma_get_cache_alignment()		1
#define DEFINE_DMA_UNMAP_ADDR(a)		dma_addr_t a
#define DEFINE_DMA_UNMAP_LEN(a)			__u32 a
#define dma_unmap_addr(p, a)			((p)->a)
#define dma_unmap_addr_set(p, a, v)		((p)->a = (v))
#define dma_unmap_len(p, a)			((p)->a)
#define dma_unmap_len_set(p, a, v)		((p)->a = (v))

#include <linux/dmapool.h>
#endif
