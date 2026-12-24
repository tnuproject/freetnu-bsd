/*
 * FreeTNU: a window: a picture a head shows
 * Written from how nouveau uses it. BSD 2-Clause license, see LICENSE.
 */
#ifndef _FREETNU_NOUVEAU_DISPNV50_WNDW_H
#define _FREETNU_NOUVEAU_DISPNV50_WNDW_H
#include "disp.h"
#include "atom.h"
#include "lut.h"
#include <nvif/push.h>

struct nv50_wndw_ctxdma {
	struct list_head head;
	struct nvif_object object;
};

struct nv50_wndw {
	const struct nv50_wndw_func *func;
	const struct nv50_wimm_func *immd;
	int id;
	struct {
		enum nv50_disp_interlock_type type;
		u32 data;
		u32 wimm;
	} interlock;
	struct {
		struct nvif_object *parent;
		struct list_head list;	/* struct nv50_wndw_ctxdma */
	} ctxdma;
	struct drm_plane plane;
	struct nv50_lut ilut;
	struct nv50_dmac wndw;
	struct nv50_dmac wimm;
	u16 ntfy;		/* in struct nv50_disp's `sync` */
	u16 sema;
	u32 data;
};
#define nv50_wndw(p)		container_of((p), struct nv50_wndw, plane)

struct nv50_wndw_func {
	int (*acquire)(struct nv50_wndw *, struct nv50_wndw_atom *, struct nv50_head_atom *);
	void (*release)(struct nv50_wndw *, struct nv50_wndw_atom *, struct nv50_head_atom *);
	void (*prepare)(struct nv50_wndw *, struct nv50_head_atom *, struct nv50_wndw_atom *);
	int (*sema_set)(struct nv50_wndw *, struct nv50_wndw_atom *);
	int (*sema_clr)(struct nv50_wndw *);
	void (*ntfy_reset)(struct nouveau_bo *, u32 offset);
	int (*ntfy_set)(struct nv50_wndw *, struct nv50_wndw_atom *);
	int (*ntfy_clr)(struct nv50_wndw *);
	int (*ntfy_wait_begun)(struct nouveau_bo *, u32 offset, struct nvif_device *);
	void (*ilut)(struct nv50_wndw *, struct nv50_wndw_atom *, int size);
	int ilut_size;
	bool ilut_identity;
	bool olut_core;
	int (*xlut_set)(struct nv50_wndw *, struct nv50_wndw_atom *);
	int (*xlut_clr)(struct nv50_wndw *);
	void (*csc)(struct nv50_wndw *, struct nv50_wndw_atom *, const struct drm_color_ctm *);
	int (*csc_set)(struct nv50_wndw *, struct nv50_wndw_atom *);
	int (*csc_clr)(struct nv50_wndw *);
	int (*image_set)(struct nv50_wndw *, struct nv50_wndw_atom *);
	int (*image_clr)(struct nv50_wndw *);
	int (*scale_set)(struct nv50_wndw *, struct nv50_wndw_atom *);
	int (*blend_set)(struct nv50_wndw *, struct nv50_wndw_atom *);
	int (*update)(struct nv50_wndw *, u32 *interlock);
};

/* what of a window changes without its command buffer: where it is */
struct nv50_wimm_func {
	int (*point)(struct nv50_wndw *, struct nv50_wndw_atom *);
	int (*update)(struct nv50_wndw *, u32 *interlock);
};

int nv50_wndw_wait_armed(struct nv50_wndw *wndw, struct nv50_wndw_atom *asyw);
void nv50_wndw_flush_clr(struct nv50_wndw *wndw, u32 *interlock, bool flush, struct nv50_wndw_atom *asyw);
void nv50_wndw_flush_set(struct nv50_wndw *wndw, u32 *interlock, struct nv50_wndw_atom *asyw);
void nv50_wndw_ntfy_enable(struct nv50_wndw *wndw, struct nv50_wndw_atom *asyw);
int nv50_wndw_new_(const struct nv50_wndw_func *func, struct drm_device *dev, enum drm_plane_type type, const char *name, int index, const u32 *format, u32 heads, enum nv50_disp_interlock_type interlock_type, u32 interlock_data, struct nv50_wndw **pwndw);
int nv50_wndw_new(struct nouveau_drm *drm, enum drm_plane_type type, int index, struct nv50_wndw **pwndw);
extern const struct drm_plane_funcs nv50_wndw;
int wndwc37e_blend_set(struct nv50_wndw *wndw, struct nv50_wndw_atom *asyw);
int wndwc37e_image_clr(struct nv50_wndw *wndw);
int wndwc37e_ntfy_clr(struct nv50_wndw *wndw);
int wndwc37e_ntfy_set(struct nv50_wndw *wndw, struct nv50_wndw_atom *asyw);
int wndwc37e_sema_clr(struct nv50_wndw *wndw);
int wndwc37e_sema_set(struct nv50_wndw *wndw, struct nv50_wndw_atom *asyw);
int wndwc37e_update(struct nv50_wndw *wndw, u32 *interlock);
void wndwc37e_release(struct nv50_wndw *wndw, struct nv50_wndw_atom *asyw, struct nv50_head_atom *asyh);
int wndwc37e_acquire(struct nv50_wndw *wndw, struct nv50_wndw_atom *asyw, struct nv50_head_atom *asyh);
int wndwc37e_new_(const struct nv50_wndw_func *func, struct nouveau_drm *drm, enum drm_plane_type type, int index, s32 oclass, u32 heads, struct nv50_wndw **pwndw);
int wndwc37e_new(struct nouveau_drm *drm, enum drm_plane_type type, int index, s32 oclass, struct nv50_wndw **pwndw);
int wndwc57e_csc_clr(struct nv50_wndw *wndw);
int wndwc57e_csc_set(struct nv50_wndw *wndw, struct nv50_wndw_atom *asyw);
int wndwc57e_ilut_clr(struct nv50_wndw *wndw);
int wndwc57e_ilut_set(struct nv50_wndw *wndw, struct nv50_wndw_atom *asyw);
void wndwc57e_ilut(struct nv50_wndw *wndw, struct nv50_wndw_atom *asyw, int size);
int wndwc57e_new(struct nouveau_drm *drm, enum drm_plane_type type, int index, s32 oclass, struct nv50_wndw **pwndw);
int wndwc67e_new(struct nouveau_drm *drm, enum drm_plane_type type, int index, s32 oclass, struct nv50_wndw **pwndw);
int wndwca7e_new(struct nouveau_drm *drm, enum drm_plane_type type, int index, s32 oclass, struct nv50_wndw **pwndw);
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
void base907c_csc(struct nv50_wndw *wndw, struct nv50_wndw_atom *asyw, const struct drm_color_ctm *ctm);
bool curs507a_space(struct nv50_wndw *wndw);
int curs507a_new_(const struct nv50_wimm_func *func, struct nouveau_drm *drm, int head, s32 oclass, u32 interlock_data, struct nv50_wndw **pwndw);
extern const struct nv50_wimm_func curs507a;

extern const u32 base507c_format[];
void head907d_olut_load(struct drm_color_lut *in, int size, void __iomem *mem);
void corec37d_ntfy_init(struct nouveau_bo *bo, u32 offset);
#endif
