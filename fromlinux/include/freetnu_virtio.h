/*
 * FreeTNU: what Linux's virtio-gpu driver uses of its kernel and
 * freetnu_linux.h does not have. Read before every file of the driver.
 * BSD 2-Clause license, see LICENSE.
 */
#ifndef _FREETNU_VIRTIO_H
#define _FREETNU_VIRTIO_H

#include <freetnu_linux.h>
#include <linux/idr.h>
#include <linux/scatterlist.h>
#include <linux/sched.h>
#include <linux/uaccess.h>
#include <linux/uuid.h>
#include <linux/wait.h>
#include <linux/workqueue.h>
#include <linux/overflow.h>
#include <linux/delay.h>
#include <linux/dma-fence.h>
#include <linux/dma-fence-array.h>
#include <xen/xen.h>
#include <drm/drm_connector.h>
#include <drm/drm_file.h>
#include <drm/drm_prime.h>
#include <drm/drm_print.h>

#define xen_domain()		false

/* memory is what the processor and the device see alike */
#define dma_sync_sgtable_for_cpu(dev, sgt, dir)		do { } while (0)
#define dma_sync_sgtable_for_device(dev, sgt, dir)	do { } while (0)

/* the name of the program that runs, `to' an array */
#define get_task_comm(to, task)						\
	strlcpy(to, (task)->p_p->ps_comm, sizeof(to))

/* a string of a program: how long it is, or `len' if that was not all */
static inline long
strncpy_from_user(char *to, const void *from, long len)
{
	long n;

	for (n = 0; n < len; n++) {
		if (copyin((const char *)from + n, to + n, 1) != 0)
			return -EFAULT;
		if (to[n] == '\0')
			break;
	}
	return n;
}

#ifndef PAGE_ALIGNED
#define PAGE_ALIGNED(x)		(((unsigned long)(x) & PAGE_MASK) == 0)
#endif
#define __KERNEL_DIV_ROUND_UP(n, d)	(((n) + (d) - 1) / (d))

/* the name of a buffer for other devices, which has no use here */
typedef struct {
	u8	b[16];
} uuid_t;

static inline int
ida_alloc(struct ida *ida, gfp_t gfp)
{
	return ida_alloc_min(ida, 0, gfp);
}

/* has `fence', or all of its parts, been made on the timeline `context'? */
static inline bool
dma_fence_match_context(struct dma_fence *fence, u64 context)
{
	struct dma_fence *f;
	unsigned int i;

	if (!dma_fence_is_array(fence))
		return fence->context == context;
	dma_fence_array_for_each(f, i, fence) {
		if (f->context != context)
			return false;
	}
	return true;
}

/* what a program can cause does not fill the kernel's log */
#undef DRM_ERROR_RATELIMITED
#define DRM_ERROR_RATELIMITED(fmt...) do {				\
	static uint64_t since;						\
	static int said;						\
	uint64_t now_us = freetnu_uptime_us();				\
									\
	if (now_us - since > 10 * 1000000) {				\
		since = now_us;						\
		said = 0;						\
	}								\
	if (said++ < 5)							\
		DRM_ERROR(fmt);						\
} while (0)

#endif
