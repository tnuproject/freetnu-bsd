/*
 * Memory that a card receives into. Linux takes pieces of pages from a pool
 * and gives them back to it. Here each piece is by itself, from what
 * core/skbuff.c keeps ready: a "page" is the address of a piece, and the
 * piece begins at its beginning.
 */
#ifndef _LX_PAGE_POOL_H
#define _LX_PAGE_POOL_H
#include <linux/skbuff.h>
#include <linux/dma-mapping.h>
#include <freetnu.h>

struct napi_struct;
struct page_pool_params {
	unsigned int	 flags, order, pool_size;
	int		 nid;
	struct device	*dev;
	struct napi_struct *napi;
	enum dma_data_direction dma_dir;
	unsigned int	 max_len, offset;
};
struct page_pool { struct page_pool_params p; };
#define PP_FLAG_DMA_MAP		1
#define PP_FLAG_DMA_SYNC_DEV	2
#define NUMA_NO_NODE		(-1)

struct page_pool *page_pool_create(const struct page_pool_params *);
void	page_pool_destroy(struct page_pool *);
#define page_pool_get_dma_dir(q)	((q)->p.dma_dir)
#define page_pool_get_dma_addr(pg)	((dma_addr_t)freetnu_vtophys(pg))
#define page_pool_alloc_frag(q, off, n, g) (*(off) = 0, (struct vm_page *)lx_frag_alloc(n))
#define pp_page_to_nmdesc(pg)		(&(struct { struct page_pool *pp; }){ NULL })
#define page_pool_put_full_page(q, pg, d) ((void)(q), (void)(d), lx_frag_free(pg))
#define page_pool_ethtool_stats_get_count() 0
#define page_pool_ethtool_stats_get_strings(d) do { } while (0)
#undef virt_to_head_page
#define virt_to_head_page(v)		((struct vm_page *)(v))
#undef page_address
#define page_address(pg)		((void *)(pg))
#undef dev_alloc_pages
#define dev_alloc_pages(o)		((struct vm_page *)lx_frag_alloc(PAGE_SIZE << (o)))
#undef put_page
#define put_page(pg)			lx_frag_free(pg)
#endif
