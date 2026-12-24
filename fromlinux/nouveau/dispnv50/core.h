/*
 * FreeTNU: the display engine's core channel
 * Written from how nouveau uses it. BSD 2-Clause license, see LICENSE.
 */
#ifndef _FREETNU_NOUVEAU_DISPNV50_CORE_H
#define _FREETNU_NOUVEAU_DISPNV50_CORE_H
#include "disp.h"
#include "atom.h"
#include "crc.h"
#include "nouveau_encoder.h"

struct nv50_core {
	const struct nv50_core_func *func;
	struct nv50_disp *disp;
	struct nv50_dmac chan;
	bool assign_windows;
};

struct nv50_core_func {
	int (*init)(struct nv50_core *);
	void (*ntfy_init)(struct nouveau_bo *, u32 offset);
	int (*caps_init)(struct nouveau_drm *, struct nv50_disp *);
	u32 caps_class;
	int (*ntfy_wait_done)(struct nouveau_bo *, u32 offset, struct nvif_device *);
	int (*update)(struct nv50_core *, u32 *interlock, bool ntfy);
	struct {
		int (*owner)(struct nv50_core *);
	} wndw;
	const struct nv50_head_func *head;
#if IS_ENABLED(CONFIG_DEBUG_FS)
	const struct nv50_crc_func *crc;
#endif
	const struct nv50_outp_func *dac, *pior, *sor;
};

void nv50_core_del(struct nv50_core **pcore);
int nv50_core_new(struct nouveau_drm *drm, struct nv50_core **pcore);
int core507d_update(struct nv50_core *core, u32 *interlock, bool ntfy);
int core507d_ntfy_wait_done(struct nouveau_bo *bo, u32 offset, struct nvif_device *device);
void core507d_ntfy_init(struct nouveau_bo *bo, u32 offset);
int core507d_read_caps(struct nv50_disp *disp);
int core507d_caps_init(struct nouveau_drm *drm, struct nv50_disp *disp);
int core507d_init(struct nv50_core *core);
int core507d_new_(const struct nv50_core_func *func, struct nouveau_drm *drm, s32 oclass, struct nv50_core **pcore);
int core507d_new(struct nouveau_drm *drm, s32 oclass, struct nv50_core **pcore);
int core827d_new(struct nouveau_drm *drm, s32 oclass, struct nv50_core **pcore);
int core907d_caps_init(struct nouveau_drm *drm, struct nv50_disp *disp);
int core907d_new(struct nouveau_drm *drm, s32 oclass, struct nv50_core **pcore);
int core917d_new(struct nouveau_drm *drm, s32 oclass, struct nv50_core **pcore);
int corec37d_wndw_owner(struct nv50_core *core);
int corec37d_update(struct nv50_core *core, u32 *interlock, bool ntfy);
int corec37d_ntfy_wait_done(struct nouveau_bo *bo, u32 offset, struct nvif_device *device);
void corec37d_ntfy_init(struct nouveau_bo *bo, u32 offset);
int corec37d_caps_init(struct nouveau_drm *drm, struct nv50_disp *disp);
int corec37d_new(struct nouveau_drm *drm, s32 oclass, struct nv50_core **pcore);
int corec57d_new(struct nouveau_drm *drm, s32 oclass, struct nv50_core **pcore);
int coreca7d_new(struct nouveau_drm *drm, s32 oclass, struct nv50_core **pcore);
extern const struct nv50_outp_func dac507d;
extern const struct nv50_outp_func dac907d;
extern const struct nv50_outp_func pior507d;
extern const struct nv50_outp_func sor507d;
extern const struct nv50_outp_func sor907d;
extern const struct nv50_outp_func sorc37d;
#endif
