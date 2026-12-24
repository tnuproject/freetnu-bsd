/*
 * FreeTNU: arguments of a memory object
 * Written from how nouveau uses it. BSD 2-Clause license, see LICENSE.
 */
#ifndef _FREETNU_NOUVEAU_INCLUDE_NVIF_IF000A_H
#define _FREETNU_NOUVEAU_INCLUDE_NVIF_IF000A_H
struct nvif_mem_v0 {
	__u8  version;
	__u8  type;
	__u8  page;
	__u8  pad03[5];
	__u64 size;
	__u64 addr;
	__u8  data[];
};

struct nvif_mem_ram_vn {
};

/* memory that exists: by its pages, or by their addresses */
struct nvif_mem_ram_v0 {
	__u8  version;
	__u8  pad01[7];
	dma_addr_t *dma;
	struct scatterlist *sgl;
};
#endif
