/*
 * FreeTNU: memory of the GF100 generation
 * Written from how nouveau uses it. BSD 2-Clause license, see LICENSE.
 */
#ifndef _FREETNU_NOUVEAU_INCLUDE_NVIF_IF900B_H
#define _FREETNU_NOUVEAU_INCLUDE_NVIF_IF900B_H
struct gf100_mem_vn {
};

struct gf100_mem_v0 {
	__u8  version;
	__u8  contig;
};

struct gf100_mem_map_vn {
};

struct gf100_mem_map_v0 {
	__u8  version;
	__u8  ro;
	__u8  kind;
};
#endif
