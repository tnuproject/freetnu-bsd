/*
 * FreeTNU: memory of the NV50 generation
 * Written from how nouveau uses it. BSD 2-Clause license, see LICENSE.
 */
#ifndef _FREETNU_NOUVEAU_INCLUDE_NVIF_IF500B_H
#define _FREETNU_NOUVEAU_INCLUDE_NVIF_IF500B_H
struct nv50_mem_vn {
};

struct nv50_mem_v0 {
	__u8  version;
	__u8  bankswz;
	__u8  contig;
};

struct nv50_mem_map_vn {
};

struct nv50_mem_map_v0 {
	__u8  version;
	__u8  ro;
	__u8  kind;
	__u8  comp;
};
#endif
