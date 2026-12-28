/* Pieces of memory for one transfer; a "page" is an address (net/page_pool/helpers.h). */
#ifndef _LX_SCATTERLIST_H
#define _LX_SCATTERLIST_H
#include <linux/types.h>
struct vm_page;
struct scatterlist { struct vm_page *pg; unsigned int offset, length; dma_addr_t dma_address; };
#define sg_page(s)		((s)->pg)
#define sg_virt(s)		((void *)((char *)(s)->pg + (s)->offset))
#define sg_set_page(s, p, n, o)	do { (s)->pg = (p); (s)->length = (n); (s)->offset = (o); } while (0)
#define sg_init_table(s, n)	memset(s, 0, (n) * sizeof(*(s)))
/* (for buses that can: core/usb.c says that it cannot) */
#define skb_to_sgvec(s, g, o, n)	0
#define sg_init_marker(s, n)	do { } while (0)
struct sg_table { struct scatterlist *sgl; unsigned int nents, orig_nents; };
#define sg_dma_address(s)	((s)->dma_address)
#define sg_dma_len(s)		((s)->length)
#define for_each_sgtable_dma_sg(t, s, i) for ((i) = 0, (s) = (t)->sgl; (i) < (t)->nents; (i)++, (s)++)
#define dma_map_sgtable(d, t, w, a)	(-ENOMEM)
#define dma_unmap_sgtable(d, t, w, a)	do { } while (0)
#endif
