/*
 * FreeTNU: address spaces and page tables of the GPU
 * Written from how nouveau uses it. BSD 2-Clause license, see LICENSE.
 */
#ifndef _FREETNU_NOUVEAU_NVKM_SUBDEV_MMU_VMM_H
#define _FREETNU_NOUVEAU_NVKM_SUBDEV_MMU_VMM_H
#include "priv.h"
#include <core/memory.h>

struct nvkm_vmm_desc;

/* what the driver knows of one page directory or table */
struct nvkm_vmm_pt {
	/* The table itself. A directory entry of GF100 to GM200 points at two:
	 * [0] large pages (or the only one), [1] small ones. */
	struct nvkm_mmu_pt *pt[2];
	u32 refs[2];		/* entries in use */

	/* the tables below, of a directory; "sparse" and "none" are no pointers */
	struct nvkm_vmm_pt **pde;
#define NVKM_VMM_PDE_SPARSE		((struct nvkm_vmm_pt *)ERR_PTR(-EBUSY))
#define NVKM_VMM_PDE_SPARSED(p)		IS_ERR(p)
#define NVKM_VMM_PDE_INVALID(p)		IS_ERR_OR_NULL(p)

	u8 page;		/* log2 of the page size it was made for */
	bool sparse;

	/* for every large page: how many of the small ones in it are in use, and
	 * whether they decide what is there */
#define NVKM_VMM_PTE_SPARSE		0x80
#define NVKM_VMM_PTE_VALID		0x40
#define NVKM_VMM_PTE_SPTES		0x3f
	u8 pte[];
};

typedef void (*nvkm_vmm_pxe_func)(struct nvkm_vmm *, struct nvkm_mmu_pt *, u32 ptei, u32 ptes);
typedef void (*nvkm_vmm_pde_func)(struct nvkm_vmm *, struct nvkm_vmm_pt *, u32 pdei);
typedef void (*nvkm_vmm_pte_func)(struct nvkm_vmm *, struct nvkm_mmu_pt *, u32 ptei, u32 ptes, struct nvkm_vmm_map *);

struct nvkm_vmm_desc_func {
	nvkm_vmm_pxe_func invalid;
	nvkm_vmm_pxe_func unmap;
	nvkm_vmm_pxe_func sparse;
	nvkm_vmm_pde_func pde;
	nvkm_vmm_pte_func mem;
	nvkm_vmm_pte_func dma;
	nvkm_vmm_pte_func sgl;
	nvkm_vmm_pte_func pfn;
	bool (*pfn_clear)(struct nvkm_vmm *, struct nvkm_mmu_pt *, u32 ptei, u32 ptes);
	nvkm_vmm_pxe_func pfn_unmap;
};

/* one level of the tables, the lowest first */
struct nvkm_vmm_desc {
	enum {
		PGD,		/* a directory */
		PGT,		/* the only table below its directory */
		SPT,		/* small pages, beside a table of large ones */
		LPT		/* large pages */
	} type;
	u8 bits;		/* of the address that it decodes */
	u8 size;		/* of an entry */
	u32 align;
	const struct nvkm_vmm_desc_func *func;
};

struct nvkm_vmm_page {
	u8 shift;
	const struct nvkm_vmm_desc *desc;
#define NVKM_VMM_PAGE_SPARSE		0x01
#define NVKM_VMM_PAGE_VRAM		0x02
#define NVKM_VMM_PAGE_HOST		0x04
#define NVKM_VMM_PAGE_COMP		0x08
#define NVKM_VMM_PAGE_Sxxx		(NVKM_VMM_PAGE_SPARSE)
#define NVKM_VMM_PAGE_xVxx		(NVKM_VMM_PAGE_VRAM)
#define NVKM_VMM_PAGE_SVxx		(NVKM_VMM_PAGE_Sxxx | NVKM_VMM_PAGE_VRAM)
#define NVKM_VMM_PAGE_xxHx		(NVKM_VMM_PAGE_HOST)
#define NVKM_VMM_PAGE_SxHx		(NVKM_VMM_PAGE_Sxxx | NVKM_VMM_PAGE_HOST)
#define NVKM_VMM_PAGE_xVHx		(NVKM_VMM_PAGE_xVxx | NVKM_VMM_PAGE_HOST)
#define NVKM_VMM_PAGE_SVHx		(NVKM_VMM_PAGE_SVxx | NVKM_VMM_PAGE_HOST)
#define NVKM_VMM_PAGE_xVxC		(NVKM_VMM_PAGE_xVxx | NVKM_VMM_PAGE_COMP)
#define NVKM_VMM_PAGE_SVxC		(NVKM_VMM_PAGE_SVxx | NVKM_VMM_PAGE_COMP)
#define NVKM_VMM_PAGE_xxHC		(NVKM_VMM_PAGE_xxHx | NVKM_VMM_PAGE_COMP)
#define NVKM_VMM_PAGE_SxHC		(NVKM_VMM_PAGE_SxHx | NVKM_VMM_PAGE_COMP)
	u8 type;
};

struct nvkm_vmm_func {
	int (*join)(struct nvkm_vmm *, struct nvkm_memory *inst);
	void (*part)(struct nvkm_vmm *, struct nvkm_memory *inst);

	int (*aper)(enum nvkm_memory_target);
	int (*valid)(struct nvkm_vmm *, void *argv, u32 argc, struct nvkm_vmm_map *);
	int (*valid2)(struct nvkm_vmm *, bool ro, bool priv, u8 kind, u8 comp, struct nvkm_vmm_map *);
	void (*flush)(struct nvkm_vmm *, int depth);

	int (*mthd)(struct nvkm_vmm *, struct nvkm_client *, u32 mthd, void *argv, u32 argc);
	void (*invalidate_pdb)(struct nvkm_vmm *, u64 addr);

	u64 page_block;		/* pages of different sizes do not share one of these */
	const struct nvkm_vmm_page page[];
};

struct nvkm_vmm_join {
	struct nvkm_memory *inst;
	struct list_head head;
};

/* A page of the system as programs' memory: struct nvif_vmm_pfnmap_v0 */
#define NVKM_VMM_PFN_ADDR		0xfffffffffffff000ULL
#define NVKM_VMM_PFN_ADDR_SHIFT		12
#define NVKM_VMM_PFN_APER		0x00000000000000f0ULL
#define NVKM_VMM_PFN_HOST		0x0000000000000000ULL
#define NVKM_VMM_PFN_VRAM		0x0000000000000010ULL
#define NVKM_VMM_PFN_A			0x0000000000000004ULL
#define NVKM_VMM_PFN_W			0x0000000000000002ULL
#define NVKM_VMM_PFN_V			0x0000000000000001ULL
#define NVKM_VMM_PFN_NONE		0x0000000000000000ULL

/* are the addresses between the two parts that the kernel hands out? */
static inline bool
nvkm_vmm_in_managed_range(struct nvkm_vmm *vmm, u64 start, u64 size)
{
	const u64 end = start + size;

	return (start >= vmm->managed.p.addr && end <= vmm->managed.p.addr + vmm->managed.p.size) ||
	       (start >= vmm->managed.n.addr && end <= vmm->managed.n.addr + vmm->managed.n.size);
}

#define VMM_PRINT(l, v, p, f, a...) do {				\
	struct nvkm_vmm *_vmm = (v);					\
	if (CONFIG_NOUVEAU_DEBUG >= (l) && _vmm->debug >= (l))		\
		nvkm_printk_(&_vmm->mmu->subdev, 0, p, "%s: "f"\n", _vmm->name, ##a); \
} while (0)
#define VMM_DEBUG(v, f, a...)	VMM_PRINT(NV_DBG_DEBUG, (v), info, f, ##a)
#define VMM_TRACE(v, f, a...)	VMM_PRINT(NV_DBG_TRACE, (v), info, f, ##a)
#define VMM_SPAM(v, f, a...)	VMM_PRINT(NV_DBG_SPAM, (v), dbg, f, ##a)

/* write entries: one of 32, 64 or 128 bits (WO), or the same one often (FO) */
#define VMM_WO032(pt, vmm, o, d)	nvkm_wo32((pt)->memory, (pt)->base + (o), (d))
#define VMM_WO064(pt, vmm, o, d)	nvkm_wo64((pt)->memory, (pt)->base + (o), (d))
#define VMM_WO128(pt, vmm, o, lo, hi) do {				\
	u32 _at = (pt)->base + (o);					\
	nvkm_wo64((pt)->memory, _at + 0, (lo));				\
	nvkm_wo64((pt)->memory, _at + 8, (hi));				\
} while (0)
#define VMM_FO032(pt, vmm, o, d, c)	nvkm_fo32((pt)->memory, (pt)->base + (o), (d), (c))
#define VMM_FO064(pt, vmm, o, d, c)	nvkm_fo64((pt)->memory, (pt)->base + (o), (d), (c))
#define VMM_FO128(pt, vmm, o, lo, hi, c) do {				\
	u32 _off = (o), _n = (c);					\
	nvkm_kmap((pt)->memory);					\
	for (; _n; _n--, _off += 16)					\
		VMM_WO128(pt, vmm, _off, (lo), (hi));			\
	nvkm_done((pt)->memory);					\
} while (0)

/* Go through the memory of a mapping piece by piece. `at` and `len` are where
 * the current piece is and how long, `next` goes to the one after it; map->off
 * is how far into the piece the mapping has come. */
#define VMM_MAP_ITER(vmm, pt, ptei, ptes, map, fill, at, len, next) do { \
	nvkm_kmap((pt)->memory);					\
	while (ptes) {							\
		const u64 _len = (len);					\
		const u64 _addr = (at) + (map)->off;			\
		const u32 _n = min_t(u64, (_len - (map)->off) >> (map)->page->shift, (ptes)); \
		fill((vmm), (pt), (ptei), _n, (map), _addr);		\
		(ptei) += _n;						\
		(ptes) -= _n;						\
		(map)->off += (u64)_n << (map)->page->shift;		\
		if ((map)->off >= _len) {				\
			(map)->off = 0;					\
			next;						\
		}							\
	}								\
	nvkm_done((pt)->memory);					\
} while (0)

#define VMM_MAP_ITER_MEM(vmm, pt, ptei, ptes, map, fill)		\
	VMM_MAP_ITER(vmm, pt, ptei, ptes, map, fill,			\
	    (u64)(map)->mem->offset << NVKM_RAM_MM_SHIFT,		\
	    (u64)(map)->mem->length << NVKM_RAM_MM_SHIFT,		\
	    (map)->mem = (map)->mem->next)
#define VMM_MAP_ITER_DMA(vmm, pt, ptei, ptes, map, fill)		\
	VMM_MAP_ITER(vmm, pt, ptei, ptes, map, fill,			\
	    *(map)->dma, PAGE_SIZE, (map)->dma++)
#define VMM_MAP_ITER_SGL(vmm, pt, ptei, ptes, map, fill)		\
	VMM_MAP_ITER(vmm, pt, ptei, ptes, map, fill,			\
	    sg_dma_address((map)->sgl), sg_dma_len((map)->sgl), (map)->sgl = sg_next((map)->sgl))

struct nvkm_vma *nvkm_vma_new(u64 addr, u64 size);
struct nvkm_vma *nvkm_vma_tail(struct nvkm_vma *vma, u64 tail);
struct nvkm_vma *nvkm_vmm_node_search(struct nvkm_vmm *vmm, u64 addr);
struct nvkm_vma *nvkm_vmm_node_split(struct nvkm_vmm *vmm, struct nvkm_vma *vma, u64 addr, u64 size);
int nvkm_vmm_new_(const struct nvkm_vmm_func *func, struct nvkm_mmu *mmu, u32 hdr, bool managed, u64 addr, u64 size, struct lock_class_key *key, const char *name, struct nvkm_vmm **pvmm);
int nvkm_vmm_pfn_unmap(struct nvkm_vmm *vmm, u64 addr, u64 size);
int nvkm_vmm_pfn_map(struct nvkm_vmm *vmm, u8 shift, u64 addr, u64 size, u64 *pfn);
void nvkm_vmm_unmap_region(struct nvkm_vmm *vmm, struct nvkm_vma *vma);
void nvkm_vmm_unmap_locked(struct nvkm_vmm *vmm, struct nvkm_vma *vma, bool pfn);
void nvkm_vmm_put_locked(struct nvkm_vmm *vmm, struct nvkm_vma *vma);
int nvkm_vmm_get_locked(struct nvkm_vmm *vmm, bool getref, bool mapref, bool sparse, u8 shift, u8 align, u64 size, struct nvkm_vma **pvma);
void nvkm_vmm_raw_unmap(struct nvkm_vmm *vmm, u64 addr, u64 size, bool sparse, u8 refd);
void nvkm_vmm_raw_put(struct nvkm_vmm *vmm, u64 addr, u64 size, u8 refd);
int nvkm_vmm_raw_get(struct nvkm_vmm *vmm, u64 addr, u64 size, u8 refd);
int nvkm_vmm_raw_sparse(struct nvkm_vmm *vmm, u64 addr, u64 size, bool ref);
void gf100_vmm_pgt_sgl(struct nvkm_vmm *vmm, struct nvkm_mmu_pt *pt, u32 ptei, u32 ptes, struct nvkm_vmm_map *map);
void gf100_vmm_pgt_dma(struct nvkm_vmm *vmm, struct nvkm_mmu_pt *pt, u32 ptei, u32 ptes, struct nvkm_vmm_map *map);
void gf100_vmm_pgt_mem(struct nvkm_vmm *vmm, struct nvkm_mmu_pt *pt, u32 ptei, u32 ptes, struct nvkm_vmm_map *map);
void gf100_vmm_pgt_unmap(struct nvkm_vmm *vmm, struct nvkm_mmu_pt *pt, u32 ptei, u32 ptes);
void gf100_vmm_pgd_pde(struct nvkm_vmm *vmm, struct nvkm_vmm_pt *pgd, u32 pdei);
void gf100_vmm_invalidate_pdb(struct nvkm_vmm *vmm, u64 addr);
void gf100_vmm_invalidate(struct nvkm_vmm *vmm, u32 type);
void gf100_vmm_flush(struct nvkm_vmm *vmm, int depth);
int gf100_vmm_valid(struct nvkm_vmm *vmm, void *argv, u32 argc, struct nvkm_vmm_map *map);
int gf100_vmm_aper(enum nvkm_memory_target target);
void gf100_vmm_part(struct nvkm_vmm *vmm, struct nvkm_memory *inst);
int gf100_vmm_join_(struct nvkm_vmm *vmm, struct nvkm_memory *inst, u64 base);
int gf100_vmm_join(struct nvkm_vmm *vmm, struct nvkm_memory *inst);
int gf100_vmm_new_(const struct nvkm_vmm_func *func_16, const struct nvkm_vmm_func *func_17, struct nvkm_mmu *mmu, bool managed, u64 addr, u64 size, void *argv, u32 argc, struct lock_class_key *key, const char *name, struct nvkm_vmm **pvmm);
int gf100_vmm_new(struct nvkm_mmu *mmu, bool managed, u64 addr, u64 size, void *argv, u32 argc, struct lock_class_key *key, const char *name, struct nvkm_vmm **pvmm);
extern const struct nvkm_vmm_desc_func gf100_vmm_pgt;
extern const struct nvkm_vmm_desc_func gf100_vmm_pgd;
int gh100_vmm_new(struct nvkm_mmu *mmu, bool managed, u64 addr, u64 size, void *argv, u32 argc, struct lock_class_key *key, const char *name, struct nvkm_vmm **pvmm);
void gk104_vmm_lpt_invalid(struct nvkm_vmm *vmm, struct nvkm_mmu_pt *pt, u32 ptei, u32 ptes);
int gk104_vmm_new(struct nvkm_mmu *mmu, bool managed, u64 addr, u64 size, void *argv, u32 argc, struct lock_class_key *key, const char *name, struct nvkm_vmm **pvmm);
extern const struct nvkm_vmm_desc gk104_vmm_desc_17_12[];
extern const struct nvkm_vmm_desc gk104_vmm_desc_17_17[];
extern const struct nvkm_vmm_desc gk104_vmm_desc_16_12[];
extern const struct nvkm_vmm_desc gk104_vmm_desc_16_16[];
int gk20a_vmm_aper(enum nvkm_memory_target target);
int gk20a_vmm_new(struct nvkm_mmu *mmu, bool managed, u64 addr, u64 size, void *argv, u32 argc, struct lock_class_key *key, const char *name, struct nvkm_vmm **pvmm);
int gm200_vmm_join_(struct nvkm_vmm *vmm, struct nvkm_memory *inst, u64 base);
int gm200_vmm_join(struct nvkm_vmm *vmm, struct nvkm_memory *inst);
int gm200_vmm_new_(const struct nvkm_vmm_func *func_16, const struct nvkm_vmm_func *func_17, struct nvkm_mmu *mmu, bool managed, u64 addr, u64 size, void *argv, u32 argc, struct lock_class_key *key, const char *name, struct nvkm_vmm **pvmm);
int gm200_vmm_new(struct nvkm_mmu *mmu, bool managed, u64 addr, u64 size, void *argv, u32 argc, struct lock_class_key *key, const char *name, struct nvkm_vmm **pvmm);
int gm200_vmm_new_fixed(struct nvkm_mmu *mmu, bool managed, u64 addr, u64 size, void *argv, u32 argc, struct lock_class_key *key, const char *name, struct nvkm_vmm **pvmm);
extern const struct nvkm_vmm_desc gm200_vmm_desc_17_12[];
extern const struct nvkm_vmm_desc gm200_vmm_desc_17_17[];
extern const struct nvkm_vmm_desc gm200_vmm_desc_16_12[];
extern const struct nvkm_vmm_desc gm200_vmm_desc_16_16[];
int gm20b_vmm_new(struct nvkm_mmu *mmu, bool managed, u64 addr, u64 size, void *argv, u32 argc, struct lock_class_key *key, const char *name, struct nvkm_vmm **pvmm);
int gm20b_vmm_new_fixed(struct nvkm_mmu *mmu, bool managed, u64 addr, u64 size, void *argv, u32 argc, struct lock_class_key *key, const char *name, struct nvkm_vmm **pvmm);
int gp100_vmm_valid(struct nvkm_vmm *vmm, void *argv, u32 argc, struct nvkm_vmm_map *map);
int gp100_vmm_mthd(struct nvkm_vmm *vmm, struct nvkm_client *client, u32 mthd, void *argv, u32 argc);
void gp100_vmm_invalidate_pdb(struct nvkm_vmm *vmm, u64 addr);
void gp100_vmm_flush(struct nvkm_vmm *vmm, int depth);
int gp100_vmm_join(struct nvkm_vmm *vmm, struct nvkm_memory *inst);
int gp100_vmm_new_(const struct nvkm_vmm_func *func, struct nvkm_mmu *mmu, bool managed, u64 addr, u64 size, void *argv, u32 argc, struct lock_class_key *key, const char *name, struct nvkm_vmm **pvmm);
int gp100_vmm_new(struct nvkm_mmu *mmu, bool managed, u64 addr, u64 size, void *argv, u32 argc, struct lock_class_key *key, const char *name, struct nvkm_vmm **pvmm);
extern const struct nvkm_vmm_desc gp100_vmm_desc_16[];
extern const struct nvkm_vmm_desc gp100_vmm_desc_12[];
int gp10b_vmm_new(struct nvkm_mmu *mmu, bool managed, u64 addr, u64 size, void *argv, u32 argc, struct lock_class_key *key, const char *name, struct nvkm_vmm **pvmm);
int gv100_vmm_join(struct nvkm_vmm *vmm, struct nvkm_memory *inst);
int gv100_vmm_new(struct nvkm_mmu *mmu, bool managed, u64 addr, u64 size, void *argv, u32 argc, struct lock_class_key *key, const char *name, struct nvkm_vmm **pvmm);
int mcp77_vmm_new(struct nvkm_mmu *mmu, bool managed, u64 addr, u64 size, void *argv, u32 argc, struct lock_class_key *key, const char *name, struct nvkm_vmm **pvmm);
int nv04_vmm_valid(struct nvkm_vmm *vmm, void *argv, u32 argc, struct nvkm_vmm_map *map);
int nv04_vmm_new_(const struct nvkm_vmm_func *func, struct nvkm_mmu *mmu, u32 pd_header, bool managed, u64 addr, u64 size, void *argv, u32 argc, struct lock_class_key *key, const char *name, struct nvkm_vmm **pvmm);
int nv04_vmm_new(struct nvkm_mmu *mmu, bool managed, u64 addr, u64 size, void *argv, u32 argc, struct lock_class_key *key, const char *name, struct nvkm_vmm **pvmm);
int nv41_vmm_new(struct nvkm_mmu *mmu, bool managed, u64 addr, u64 size, void *argv, u32 argc, struct lock_class_key *key, const char *name, struct nvkm_vmm **pvmm);
int nv44_vmm_new(struct nvkm_mmu *mmu, bool managed, u64 addr, u64 size, void *argv, u32 argc, struct lock_class_key *key, const char *name, struct nvkm_vmm **pvmm);
void nv50_vmm_flush(struct nvkm_vmm *vmm, int level);
int nv50_vmm_valid(struct nvkm_vmm *vmm, void *argv, u32 argc, struct nvkm_vmm_map *map);
void nv50_vmm_part(struct nvkm_vmm *vmm, struct nvkm_memory *inst);
int nv50_vmm_join(struct nvkm_vmm *vmm, struct nvkm_memory *inst);
int nv50_vmm_new(struct nvkm_mmu *mmu, bool managed, u64 addr, u64 size, void *argv, u32 argc, struct lock_class_key *key, const char *name, struct nvkm_vmm **pvmm);
extern const struct nvkm_vmm_desc nv50_vmm_desc_12[];
extern const struct nvkm_vmm_desc nv50_vmm_desc_16[];
void tu102_vmm_flush(struct nvkm_vmm *vmm, int depth);
int tu102_vmm_new(struct nvkm_mmu *mmu, bool managed, u64 addr, u64 size, void *argv, u32 argc, struct lock_class_key *key, const char *name, struct nvkm_vmm **pvmm);
#endif
