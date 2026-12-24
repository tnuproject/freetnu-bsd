/*
 * FreeTNU: page faults of the GPU
 * Written from how nouveau uses it. BSD 2-Clause license, see LICENSE.
 */
#ifndef _FREETNU_NOUVEAU_INCLUDE_NVKM_SUBDEV_FAULT_H
#define _FREETNU_NOUVEAU_INCLUDE_NVKM_SUBDEV_FAULT_H
#include <core/subdev.h>
#include <core/event.h>
#include <core/object.h>

/* one page fault, as the GPU tells it */
struct nvkm_fault_data {
	u64 addr;
	u64 inst;		/* the channel's memory */
	u64 time;
	u8 engine;
	u8 valid;
	u8 gpc;
	u8 hub;
	u8 access;
	u8 client;
	u8 reason;
};

struct nvkm_fault {
	const struct nvkm_fault_func *func;
	struct nvkm_subdev subdev;

	struct nvkm_inth info_fault;

	struct nvkm_fault_buffer *buffer[2];
	int buffer_nr;

#define NVKM_FAULT_BUFFER_EVENT_PENDING	BIT(0)
	struct nvkm_event event;

	/* the faults that nobody repeats: this driver looks at them itself */
	struct nvkm_event_ntfy nrpfb;
	struct work_struct nrpfb_work;

	struct nvkm_device_oclass user;
};

int gp100_fault_new(struct nvkm_device *device, enum nvkm_subdev_type type, int inst, struct nvkm_fault **pfault);
int gp10b_fault_new(struct nvkm_device *device, enum nvkm_subdev_type type, int inst, struct nvkm_fault **pfault);
int gv100_fault_new(struct nvkm_device *device, enum nvkm_subdev_type type, int inst, struct nvkm_fault **pfault);
int tu102_fault_new(struct nvkm_device *device, enum nvkm_subdev_type type, int inst, struct nvkm_fault **pfault);
#endif
