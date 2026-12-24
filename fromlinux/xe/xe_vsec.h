/*
 * FreeTNU: the telemetry of Intel's discrete cards (a device of its own below
 * the card, which another driver reads on Linux) is not supported.
 * BSD 2-Clause license, see LICENSE.
 */
#ifndef _XE_VSEC_H_
#define _XE_VSEC_H_

#include <linux/errno.h>
#include <linux/types.h>

struct device;
struct xe_device;

static inline void xe_vsec_init(struct xe_device *xe) { }

static inline int
xe_pmt_telem_read(struct device *dev, u32 guid, u64 *data, loff_t user_offset, u32 count)
{
	return -ENODEV;
}

#endif
