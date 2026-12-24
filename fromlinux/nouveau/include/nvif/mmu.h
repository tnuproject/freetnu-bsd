/*
 * FreeTNU: the memory management unit: heaps, kinds of memory, page kinds
 * Written from how nouveau uses it. BSD 2-Clause license, see LICENSE.
 */
#ifndef _FREETNU_NOUVEAU_INCLUDE_NVIF_MMU_H
#define _FREETNU_NOUVEAU_INCLUDE_NVIF_MMU_H
#include <nvif/object.h>

/* what a type of memory is good for */
#define NVIF_MEM_VRAM		0x01
#define NVIF_MEM_HOST		0x02
#define NVIF_MEM_COMP		0x04
#define NVIF_MEM_DISP		0x08
#define NVIF_MEM_KIND		0x10
#define NVIF_MEM_MAPPABLE	0x20
#define NVIF_MEM_COHERENT	0x40
#define NVIF_MEM_UNCACHED	0x80

struct nvif_mmu {
	struct nvif_object object;
	u8 dmabits;		/* of an address the GPU can reach */
	u8 heap_nr;
	u8 type_nr;
	u8 kind_inv;		/* the entry of `kind` that says "not a kind" */
	u16 kind_nr;
	s32 mem;		/* the class of its memory objects */
	struct {
		u64 size;
	} *heap;
	struct {
		u8 type;	/* NVIF_MEM_* */
		u8 heap;
	} *type;
	u8 *kind;		/* page kind -> the same one without compression */
};

int nvif_mmu_ctor(struct nvif_object *parent, const char *name, s32 oclass, struct nvif_mmu *);
void nvif_mmu_dtor(struct nvif_mmu *);

/* the first type of memory that has all of `want` */
static inline int
nvif_mmu_type(struct nvif_mmu *mmu, u8 want)
{
	int i;

	for (i = 0; i < mmu->type_nr; i++)
		if ((mmu->type[i].type & want) == want)
			return i;
	return -EINVAL;
}

/* 0, plain memory, is always one */
static inline bool
nvif_mmu_kind_valid(struct nvif_mmu *mmu, u8 kind)
{
	return kind == 0 || (kind < mmu->kind_nr && mmu->kind[kind] != mmu->kind_inv);
}
#endif
