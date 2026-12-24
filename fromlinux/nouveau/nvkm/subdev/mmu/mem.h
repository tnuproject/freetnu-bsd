/*
 * FreeTNU: the kinds of memory that an address space maps
 * Written from how nouveau uses it. BSD 2-Clause license, see LICENSE.
 */
#ifndef _FREETNU_NOUVEAU_NVKM_SUBDEV_MMU_MEM_H
#define _FREETNU_NOUVEAU_NVKM_SUBDEV_MMU_MEM_H
#include "priv.h"

int nvkm_mem_map_host(struct nvkm_memory *memory, void **pmap);
int nvkm_mem_new_type(struct nvkm_mmu *mmu, int type, u8 page, u64 size, void *argv, u32 argc, struct nvkm_memory **pmemory);
int gf100_mem_map(struct nvkm_mmu *mmu, struct nvkm_memory *memory, void *argv, u32 argc, u64 *paddr, u64 *psize, struct nvkm_vma **pvma);
int gf100_mem_new(struct nvkm_mmu *mmu, int type, u8 page, u64 size, void *argv, u32 argc, struct nvkm_memory **pmemory);
int nv04_mem_map(struct nvkm_mmu *mmu, struct nvkm_memory *memory, void *argv, u32 argc, u64 *paddr, u64 *psize, struct nvkm_vma **pvma);
int nv04_mem_new(struct nvkm_mmu *mmu, int type, u8 page, u64 size, void *argv, u32 argc, struct nvkm_memory **pmemory);
int nv50_mem_map(struct nvkm_mmu *mmu, struct nvkm_memory *memory, void *argv, u32 argc, u64 *paddr, u64 *psize, struct nvkm_vma **pvma);
int nv50_mem_new(struct nvkm_mmu *mmu, int type, u8 page, u64 size, void *argv, u32 argc, struct nvkm_memory **pmemory);
#endif
