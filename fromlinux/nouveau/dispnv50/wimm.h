/*
 * FreeTNU: where a window is
 * Written from how nouveau uses it. BSD 2-Clause license, see LICENSE.
 */
#ifndef _FREETNU_NOUVEAU_DISPNV50_WIMM_H
#define _FREETNU_NOUVEAU_DISPNV50_WIMM_H
#include "wndw.h"

int nv50_wimm_init(struct nouveau_drm *drm, struct nv50_wndw *wndw);
int wimmc37b_init(struct nouveau_drm *drm, s32 oclass, struct nv50_wndw *wndw);
#endif
