/*
 * FreeTNU: what a virtio driver taken from Linux calls of Linux's virtio
 * core, for modern PCI devices with split queues. Written from the virtio
 * specification (1.2); the code is freetnu/drm/virtio_core.c.
 * BSD 2-Clause license, see LICENSE.
 */
#ifndef _LINUX_VIRTIO_H
#define _LINUX_VIRTIO_H

#include <linux/types.h>
#include <linux/scatterlist.h>
#include <linux/spinlock.h>
#include <linux/virtio_ring.h>

struct virtio_device;

struct virtqueue {
	struct virtio_device	*vdev;
	const char		*name;
	void			(*callback)(struct virtqueue *);
	unsigned int		index;
	/* how many requests more it takes; one request is one descriptor */
	unsigned int		num_free;

	/* the rest is virtio_core.c's */
	unsigned int		size;
	paddr_t			ring;		/* the three parts, contiguous */
	size_t			ring_pages;
	struct vring		vr;
	struct vring_desc	*small;		/* a short table for each */
	struct virtio_slot	*slots;
	unsigned int		free_head;
	uint16_t		avail, published, used;
	paddr_t			spare[4];	/* pages for longer tables */
	unsigned int		nspare;
	volatile uint16_t	*doorbell;
};

/*
 * A piece of kernel memory, wherever its pages are. (In a scatterlist of the
 * driver's pages every entry has its page.)
 */
static inline void
sg_init_one(struct scatterlist *sg, const void *buf, unsigned int len)
{
	sg->__page = NULL;
	sg->dma_address = (dma_addr_t)buf;
	sg->offset = 0;
	sg->length = len;
	sg->end = true;
}

/*
 * The most pieces of memory one request can have: the specification allows
 * no more than the queue has places.
 */
unsigned int virtqueue_max_pieces(struct virtqueue *);
/* is there room for a request of this many? */
bool	virtqueue_room(struct virtqueue *, unsigned int pieces);
unsigned int virtqueue_pieces(struct scatterlist *sgs[], unsigned int n);

/*
 * Hand `out' lists of memory to read and then `in' lists to write to the
 * device. It does not look at them before the next virtqueue_kick_prepare.
 * -ENOSPC: later; -EIO: the device is given up; -E2BIG.
 */
int	virtqueue_add_sgs(struct virtqueue *, struct scatterlist *sgs[],
	    unsigned int out, unsigned int in, void *data, gfp_t);
bool	virtqueue_kick_prepare(struct virtqueue *);
bool	virtqueue_notify(struct virtqueue *);
/* the next answered request, and how many bytes the device wrote */
void	*virtqueue_get_buf(struct virtqueue *, unsigned int *len);
void	virtqueue_disable_cb(struct virtqueue *);
bool	virtqueue_enable_cb(struct virtqueue *);
/* after a reset: the requests that were never answered */
void	*virtqueue_detach_unused_buf(struct virtqueue *);

#endif
