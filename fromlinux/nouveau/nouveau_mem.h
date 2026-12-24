/*
 * FreeTNU: memory of buffers
 * Written from how nouveau uses it. BSD 2-Clause license, see LICENSE.
 */
#ifndef _FREETNU_NOUVEAU_NOUVEAU_MEM_H
#define _FREETNU_NOUVEAU_NOUVEAU_MEM_H
#include <drm/ttm/ttm_bo.h>
#include <nvif/mem.h>
#include <nvif/vmm.h>
struct nouveau_drm;

/* the memory behind a buffer */
struct nouveau_mem {
	struct ttm_resource base;
	struct nouveau_drm *drm;
	u8 kind;		/* how it is laid out: tiles, compression */
	u8 comp;
	struct nvif_mem mem;
	struct nvif_vma vma[2];	/* where the engine that copies sees it, old and new */
};

static inline struct nouveau_mem *
nouveau_mem(struct ttm_resource *reg)
{
	return container_of(reg, struct nouveau_mem, base);
}

int nouveau_mem_map(struct nouveau_mem *mem, struct nvif_vmm *vmm, struct nvif_vma *vma);
void nouveau_mem_fini(struct nouveau_mem *mem);
int nouveau_mem_host(struct ttm_resource *reg, struct ttm_tt *tt);
int nouveau_mem_vram(struct ttm_resource *reg, bool contig, u8 page);
void nouveau_mem_del(struct ttm_resource_manager *man, struct ttm_resource *reg);
int nouveau_mem_new(struct nouveau_drm *drm, u8 kind, u8 comp, struct ttm_resource **res);
bool nouveau_mem_intersects(struct ttm_resource *res, const struct ttm_place *place, size_t size);
bool nouveau_mem_compatible(struct ttm_resource *res, const struct ttm_place *place, size_t size);
#endif
