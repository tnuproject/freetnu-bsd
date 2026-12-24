/*
 * FreeTNU: an overlay picture, before windows
 * Written from how nouveau uses it. BSD 2-Clause license, see LICENSE.
 */
#ifndef _FREETNU_NOUVEAU_DISPNV50_OVLY_H
#define _FREETNU_NOUVEAU_DISPNV50_OVLY_H
#include "wndw.h"

int nv50_ovly_new(struct nouveau_drm *drm, int head, struct nv50_wndw **pwndw);
int ovly507e_scale_set(struct nv50_wndw *wndw, struct nv50_wndw_atom *asyw);
void ovly507e_release(struct nv50_wndw *wndw, struct nv50_wndw_atom *asyw, struct nv50_head_atom *asyh);
int ovly507e_acquire(struct nv50_wndw *wndw, struct nv50_wndw_atom *asyw, struct nv50_head_atom *asyh);
int ovly507e_new_(const struct nv50_wndw_func *func, const u32 *format, struct nouveau_drm *drm, int head, s32 oclass, u32 interlock_data, struct nv50_wndw **pwndw);
int ovly507e_new(struct nouveau_drm *drm, int head, s32 oclass, struct nv50_wndw **pwndw);
int ovly827e_ntfy_wait_begun(struct nouveau_bo *bo, u32 offset, struct nvif_device *device);
void ovly827e_ntfy_reset(struct nouveau_bo *bo, u32 offset);
int ovly827e_new(struct nouveau_drm *drm, int head, s32 oclass, struct nv50_wndw **pwndw);
int ovly907e_new(struct nouveau_drm *drm, int head, s32 oclass, struct nv50_wndw **pwndw);
extern const struct nv50_wndw_func ovly907e;
int ovly917e_new(struct nouveau_drm *drm, int head, s32 oclass, struct nv50_wndw **pwndw);
#endif
