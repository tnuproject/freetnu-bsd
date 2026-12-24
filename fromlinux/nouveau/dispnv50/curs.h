/*
 * FreeTNU: the mouse pointer
 * Written from how nouveau uses it. BSD 2-Clause license, see LICENSE.
 */
#ifndef _FREETNU_NOUVEAU_DISPNV50_CURS_H
#define _FREETNU_NOUVEAU_DISPNV50_CURS_H
#include "wndw.h"

int nv50_curs_new(struct nouveau_drm *drm, int head, struct nv50_wndw **pwndw);
bool curs507a_space(struct nv50_wndw *wndw);
int curs507a_new_(const struct nv50_wimm_func *func, struct nouveau_drm *drm, int head, s32 oclass, u32 interlock_data, struct nv50_wndw **pwndw);
int curs507a_new(struct nouveau_drm *drm, int head, s32 oclass, struct nv50_wndw **pwndw);
extern const struct nv50_wimm_func curs507a;
int curs907a_new(struct nouveau_drm *drm, int head, s32 oclass, struct nv50_wndw **pwndw);
/* a pointer has no ring: its registers must have room */
static inline int
nvif_chan_wait(struct nv50_dmac *wimm, u32 size)
{
	return curs507a_space(container_of(wimm, struct nv50_wndw, wimm)) ? 0 : -ETIMEDOUT;
}
int cursc37a_new(struct nouveau_drm *drm, int head, s32 oclass, struct nv50_wndw **pwndw);
#endif
