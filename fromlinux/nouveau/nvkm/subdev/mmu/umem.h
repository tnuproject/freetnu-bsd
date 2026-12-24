/*
 * FreeTNU: memory that a client made
 * Written from how nouveau uses it. BSD 2-Clause license, see LICENSE.
 */
#ifndef _FREETNU_NOUVEAU_NVKM_SUBDEV_MMU_UMEM_H
#define _FREETNU_NOUVEAU_NVKM_SUBDEV_MMU_UMEM_H
#include <core/object.h>
#include "mem.h"

struct nvkm_umem {
	struct nvkm_object object;
	struct nvkm_mmu *mmu;
	u8 type;			/* NVKM_MEM_* */
	bool mappable:1;
	bool io:1;			/* mapped through the GPU's window (`bar`), not in the kernel (`map`) */
	struct nvkm_memory *memory;
	struct list_head head;		/* struct nvkm_client's `umem` */
	union {
		struct nvkm_vma *bar;
		void *map;
	};
};
#define nvkm_umem(p)		container_of((p), struct nvkm_umem, object)

int nvkm_umem_new(const struct nvkm_oclass *oclass, void *argv, u32 argc, struct nvkm_object **pobject);
#endif
