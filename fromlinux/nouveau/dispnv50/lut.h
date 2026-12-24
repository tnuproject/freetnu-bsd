/*
 * FreeTNU: colour tables of the display engine
 * Written from how nouveau uses it. BSD 2-Clause license, see LICENSE.
 */
#ifndef _FREETNU_NOUVEAU_DISPNV50_LUT_H
#define _FREETNU_NOUVEAU_DISPNV50_LUT_H
#include <nvif/mem.h>
#include "disp.h"

struct nv50_disp;
struct drm_property_blob;
struct drm_color_lut;

/* a colour table, twice: one is shown while the other is filled */
struct nv50_lut {
	struct nvif_mem mem[2];
};

u32 nv50_lut_load(struct nv50_lut *lut, int buffer, struct drm_property_blob *blob, void (*load)(struct drm_color_lut *, int, void __iomem *));
void nv50_lut_fini(struct nv50_lut *lut);
int nv50_lut_init(struct nv50_disp *disp, struct nvif_mmu *mmu, struct nv50_lut *lut);
#endif
