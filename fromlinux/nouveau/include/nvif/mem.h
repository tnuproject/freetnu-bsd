/*
 * FreeTNU: memory as nvif's clients see it
 * Written from how nouveau uses it. BSD 2-Clause license, see LICENSE.
 */
#ifndef _FREETNU_NOUVEAU_INCLUDE_NVIF_MEM_H
#define _FREETNU_NOUVEAU_INCLUDE_NVIF_MEM_H
#include <nvif/mmu.h>

struct nvif_mem {
	struct nvif_object object;
	u8 type;		/* NVIF_MEM_* */
	u8 page;		/* log2 of its page size */
	u64 addr;
	u64 size;
};

int nvif_mem_ctor_type(struct nvif_mmu *, const char *name, s32 oclass, int type, u8 page, u64 size,
    void *argv, u32 argc, struct nvif_mem *);
int nvif_mem_ctor(struct nvif_mmu *, const char *name, s32 oclass, u8 type, u8 page, u64 size,
    void *argv, u32 argc, struct nvif_mem *);
int nvif_mem_ctor_map(struct nvif_mmu *, const char *name, u8 type, u64 size, struct nvif_mem *);
void nvif_mem_dtor(struct nvif_mem *);
#endif
