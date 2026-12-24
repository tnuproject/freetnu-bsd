/*
 * FreeTNU: where an overlay is
 * Written from how nouveau uses it. BSD 2-Clause license, see LICENSE.
 */
#ifndef _FREETNU_NOUVEAU_DISPNV50_OIMM_H
#define _FREETNU_NOUVEAU_DISPNV50_OIMM_H
#include "wndw.h"

int nv50_oimm_init(struct nouveau_drm *drm, struct nv50_wndw *wndw);
int oimm507b_init(struct nouveau_drm *drm, s32 oclass, struct nv50_wndw *wndw);
#endif
