/*
 * FreeTNU: the main picture of a head, before windows
 * Written from how nouveau uses it. BSD 2-Clause license, see LICENSE.
 */
#ifndef _FREETNU_NOUVEAU_DISPNV50_BASE_H
#define _FREETNU_NOUVEAU_DISPNV50_BASE_H
#include "wndw.h"

int nv50_base_new(struct nouveau_drm *drm, int head, struct nv50_wndw **pwndw);
int base507c_update(struct nv50_wndw *wndw, u32 *interlock);
int base507c_image_clr(struct nv50_wndw *wndw);
int base507c_xlut_clr(struct nv50_wndw *wndw);
int base507c_xlut_set(struct nv50_wndw *wndw, struct nv50_wndw_atom *asyw);
int base507c_ntfy_wait_begun(struct nouveau_bo *bo, u32 offset, struct nvif_device *device);
int base507c_ntfy_clr(struct nv50_wndw *wndw);
int base507c_ntfy_set(struct nv50_wndw *wndw, struct nv50_wndw_atom *asyw);
void base507c_ntfy_reset(struct nouveau_bo *bo, u32 offset);
int base507c_sema_clr(struct nv50_wndw *wndw);
int base507c_sema_set(struct nv50_wndw *wndw, struct nv50_wndw_atom *asyw);
void base507c_release(struct nv50_wndw *wndw, struct nv50_wndw_atom *asyw, struct nv50_head_atom *asyh);
int base507c_acquire(struct nv50_wndw *wndw, struct nv50_wndw_atom *asyw, struct nv50_head_atom *asyh);
int base507c_new_(const struct nv50_wndw_func *func, const u32 *format, struct nouveau_drm *drm, int head, s32 oclass, u32 interlock_data, struct nv50_wndw **pwndw);
int base507c_new(struct nouveau_drm *drm, int head, s32 oclass, struct nv50_wndw **pwndw);
int base827c_new(struct nouveau_drm *drm, int head, s32 oclass, struct nv50_wndw **pwndw);
void base907c_csc(struct nv50_wndw *wndw, struct nv50_wndw_atom *asyw, const struct drm_color_ctm *ctm);
int base907c_new(struct nouveau_drm *drm, int head, s32 oclass, struct nv50_wndw **pwndw);
extern const struct nv50_wndw_func base907c;
int base917c_new(struct nouveau_drm *drm, int head, s32 oclass, struct nv50_wndw **pwndw);
#endif
