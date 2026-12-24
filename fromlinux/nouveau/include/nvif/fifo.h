/*
 * FreeTNU: which run lists have an engine
 * Written from how nouveau uses it. BSD 2-Clause license, see LICENSE.
 */
#ifndef _FREETNU_NOUVEAU_INCLUDE_NVIF_FIFO_H
#define _FREETNU_NOUVEAU_INCLUDE_NVIF_FIFO_H
#include <nvif/device.h>

u64 nvif_fifo_runlist(struct nvif_device *, u64 engine);

/* the ones of a copy engine */
static inline u64
nvif_fifo_runlist_ce(struct nvif_device *device)
{
	u64 all = nvif_fifo_runlist(device, NV_DEVICE_HOST_RUNLIST_ENGINES_CE);
	u64 alone = all & ~nvif_fifo_runlist(device, NV_DEVICE_HOST_RUNLIST_ENGINES_GR);

	/* one that graphics does not hold up, if there is one */
	return alone ? alone : all;
}
#endif
