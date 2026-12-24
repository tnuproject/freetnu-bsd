/*
 * FreeTNU: addresses of a client
 * Written from how nouveau uses it. BSD 2-Clause license, see LICENSE.
 */
#ifndef _FREETNU_NOUVEAU_NOUVEAU_VMM_H
#define _FREETNU_NOUVEAU_NOUVEAU_VMM_H
#include <nvif/vmm.h>
struct nouveau_bo;
struct nouveau_cli;
struct nouveau_fence;
struct nouveau_mem;
struct nouveau_svmm;
struct nouveau_vmm;

/* where a buffer is in the addresses of a client */
struct nouveau_vma {
	struct nouveau_vmm *vmm;
	int refs;
	struct list_head head;	/* struct nouveau_bo's `vma_list` */
	u64 addr;
	struct nouveau_mem *mem;	/* what is there now, if something is */
	struct nouveau_fence *fence;	/* the last use */
};

struct nouveau_vmm {
	struct nouveau_cli *cli;
	struct nvif_vmm vmm;
	struct nouveau_svmm *svmm;
};

void nouveau_vma_unmap(struct nouveau_vma *vma);
int nouveau_vma_map(struct nouveau_vma *vma, struct nouveau_mem *mem);
struct nouveau_vma *nouveau_vma_find(struct nouveau_bo *nvbo, struct nouveau_vmm *vmm);
void nouveau_vma_del(struct nouveau_vma **pvma);
int nouveau_vma_new(struct nouveau_bo *nvbo, struct nouveau_vmm *vmm, struct nouveau_vma **pvma);
void nouveau_vmm_fini(struct nouveau_vmm *vmm);
int nouveau_vmm_init(struct nouveau_cli *cli, s32 oclass, struct nouveau_vmm *vmm);
#endif
