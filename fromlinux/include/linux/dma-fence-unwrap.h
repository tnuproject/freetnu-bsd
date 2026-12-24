/*
 * FreeTNU's: the fences inside a fence. A chain holds one fence per link, and
 * each of them, or the fence itself, can be an array of fences.
 */
#ifndef _LINUX_DMA_FENCE_UNWRAP_H
#define _LINUX_DMA_FENCE_UNWRAP_H

#include <linux/dma-fence.h>
#include <linux/dma-fence-array.h>
#include <linux/dma-fence-chain.h>

struct dma_fence_unwrap {
	struct dma_fence *chain;	/* the link we are at, held */
	struct dma_fence *array;	/* what is in it */
	unsigned int index;
};

static inline struct dma_fence *
dma_fence_unwrap_enter(struct dma_fence_unwrap *at)
{
	if (at->chain == NULL)
		return NULL;
	at->array = dma_fence_chain_contained(at->chain);
	at->index = 0;
	return dma_fence_array_first(at->array);
}

static inline struct dma_fence *
dma_fence_unwrap_first(struct dma_fence *head, struct dma_fence_unwrap *at)
{
	at->chain = dma_fence_get(head);
	return dma_fence_unwrap_enter(at);
}

static inline struct dma_fence *
dma_fence_unwrap_next(struct dma_fence_unwrap *at)
{
	struct dma_fence *f = dma_fence_array_next(at->array, ++at->index);

	while (f == NULL && at->chain != NULL) {
		at->chain = dma_fence_chain_walk(at->chain);
		f = dma_fence_unwrap_enter(at);
	}
	return f;
}

#define dma_fence_unwrap_for_each(f, at, head)				\
	for ((f) = dma_fence_unwrap_first(head, at); (f) != NULL;	\
	     (f) = dma_fence_unwrap_next(at))

#endif
