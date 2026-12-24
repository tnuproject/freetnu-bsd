/* FreeTNU: what Linux has in this header and the drivers in fromlinux/ use. BSD 2-Clause license, see LICENSE. */
/* A pool keeps nothing back here: it is the allocator. */
#ifndef _FT_LINUX_MEMPOOL_H
#define _FT_LINUX_MEMPOOL_H
#include <linux/slab.h>

typedef struct mempool {
	size_t size;
	int min_nr;
} mempool_t;

static inline bool
mempool_initialized(mempool_t *p)
{
	return p->size != 0;
}

static inline int
mempool_init_kmalloc_pool(mempool_t *p, int min_nr, size_t size)
{
	p->size = size;
	p->min_nr = min_nr;
	return 0;
}

static inline void
mempool_exit(mempool_t *p)
{
	p->size = 0;
}

static inline void *
mempool_alloc(mempool_t *p, gfp_t gfp)
{
	return kmalloc(p->size, gfp);
}

static inline void
mempool_free(void *element, mempool_t *p)
{
	kfree(element);
}
#endif
