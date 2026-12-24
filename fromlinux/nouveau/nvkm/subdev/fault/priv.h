/*
 * FreeTNU: page faults of the GPU, inside
 * Written from how nouveau uses it. BSD 2-Clause license, see LICENSE.
 */
#ifndef _FREETNU_NOUVEAU_NVKM_SUBDEV_FAULT_PRIV_H
#define _FREETNU_NOUVEAU_NVKM_SUBDEV_FAULT_PRIV_H
#include <subdev/fault.h>
#include <core/device.h>

#define nvkm_fault(p)		container_of((p), struct nvkm_fault, subdev)

/* a ring of faults in memory */
struct nvkm_fault_buffer {
	struct nvkm_object object;
	struct nvkm_fault *fault;
	int id;
	int entries;
	u32 get;		/* registers */
	u32 put;
	struct nvkm_memory *mem;
	u64 addr;		/* of `mem` in the GPU's window for its own data */
	struct nvkm_inth inth;
};
#define nvkm_fault_buffer(p)	container_of((p), struct nvkm_fault_buffer, object)

struct nvkm_fault_func {
	int (*oneinit)(struct nvkm_fault *);
	void (*init)(struct nvkm_fault *);
	void (*fini)(struct nvkm_fault *);
	void (*intr)(struct nvkm_fault *);
	struct {
		int nr;
		u32 entry_size;
		void (*info)(struct nvkm_fault_buffer *);
		u64 (*pin)(struct nvkm_fault_buffer *);
		void (*init)(struct nvkm_fault_buffer *);
		void (*fini)(struct nvkm_fault_buffer *);
		void (*intr)(struct nvkm_fault_buffer *, bool enable);
	} buffer;
	struct {
		struct nvkm_sclass base;
		int rp;		/* the buffer that clients may have */
	} user;
};

int nvkm_fault_new_(const struct nvkm_fault_func *func, struct nvkm_device *device, enum nvkm_subdev_type type, int inst, struct nvkm_fault **pfault);
void gp100_fault_buffer_intr(struct nvkm_fault_buffer *buffer, bool enable);
void gp100_fault_buffer_fini(struct nvkm_fault_buffer *buffer);
void gp100_fault_buffer_init(struct nvkm_fault_buffer *buffer);
u64 gp100_fault_buffer_pin(struct nvkm_fault_buffer *buffer);
void gp100_fault_buffer_info(struct nvkm_fault_buffer *buffer);
void gp100_fault_intr(struct nvkm_fault *fault);
u64 gp10b_fault_buffer_pin(struct nvkm_fault_buffer *buffer);
void gv100_fault_buffer_process(struct work_struct *work);
int gv100_fault_oneinit(struct nvkm_fault *fault);
int nvkm_ufault_new(struct nvkm_device *device, const struct nvkm_oclass *oclass, void *argv, u32 argc, struct nvkm_object **pobject);
#endif
