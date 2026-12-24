/*
 * FreeTNU: an address space that a client made
 * Written from how nouveau uses it. BSD 2-Clause license, see LICENSE.
 */
#ifndef _FREETNU_NOUVEAU_NVKM_SUBDEV_MMU_UVMM_H
#define _FREETNU_NOUVEAU_NVKM_SUBDEV_MMU_UVMM_H
#include <core/object.h>
#include "vmm.h"

struct nvkm_uvmm {
	struct nvkm_object object;
	struct nvkm_vmm *vmm;
};
#define nvkm_uvmm(p)		container_of((p), struct nvkm_uvmm, object)

int nvkm_uvmm_new(const struct nvkm_oclass *oclass, void *argv, u32 argc, struct nvkm_object **pobject);
#endif
