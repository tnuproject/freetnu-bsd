/*
 * FreeTNU: address spaces of the GM200 generation
 * Written from how nouveau uses it. BSD 2-Clause license, see LICENSE.
 */
#ifndef _FREETNU_NOUVEAU_INCLUDE_NVIF_IFB00D_H
#define _FREETNU_NOUVEAU_INCLUDE_NVIF_IFB00D_H
struct gm200_vmm_vn {
};

struct gm200_vmm_v0 {
	__u8  version;
	__u8  bigpage;		/* log2 of the big pages' size */
};

struct gm200_vmm_map_vn {
};
#endif
