/* FreeTNU: Linux has more in this header than the driver uses. BSD 2-Clause license, see LICENSE. */
#ifndef _LINUX_VIRTIO_RING_H
#define _LINUX_VIRTIO_RING_H

#include <linux/types.h>
#ifndef __KERNEL__
#define __KERNEL__
#include <uapi/linux/virtio_ring.h>
#undef __KERNEL__
#else
#include <uapi/linux/virtio_ring.h>
#endif

#endif
