/*
 * FreeTNU: the memory management unit as clients see it
 * Written from how nouveau uses it. BSD 2-Clause license, see LICENSE.
 */
#ifndef _FREETNU_NOUVEAU_NVKM_SUBDEV_MMU_UMMU_H
#define _FREETNU_NOUVEAU_NVKM_SUBDEV_MMU_UMMU_H
#include <core/object.h>
#include "priv.h"

struct nvkm_ummu {
	struct nvkm_object object;
	struct nvkm_mmu *mmu;
};
#define nvkm_ummu(p)		container_of((p), struct nvkm_ummu, object)

int nvkm_ummu_new(struct nvkm_device *device, const struct nvkm_oclass *oclass, void *argv, u32 argc, struct nvkm_object **pobject);
#endif
