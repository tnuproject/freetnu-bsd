/*
 * FreeTNU: the display engine from NV50 on
 * Written from how nouveau uses it. BSD 2-Clause license, see LICENSE.
 */
#ifndef _FREETNU_NOUVEAU_DISPNV50_DISP_H
#define _FREETNU_NOUVEAU_DISPNV50_DISP_H
#include <linux/workqueue.h>
#include <nvif/mem.h>
#include <nvif/push.h>
#include "nouveau_display.h"
#include "nouveau_encoder.h"

struct nv50_msto;
struct nv50_head;
struct nv50_head_atom;
struct nv50_core;
struct nouveau_bo;

/* the channels whose changes appear in one frame */
enum nv50_disp_interlock_type {
	NV50_DISP_INTERLOCK_CORE = 0,
	NV50_DISP_INTERLOCK_CURS,
	NV50_DISP_INTERLOCK_BASE,
	NV50_DISP_INTERLOCK_OVLY,
	NV50_DISP_INTERLOCK_WNDW,
	NV50_DISP_INTERLOCK_WIMM,
	NV50_DISP_INTERLOCK__SIZE
};

struct nv50_disp {
	struct nvif_disp *disp;
	struct nv50_core *core;
	struct nvif_object caps;
	struct nouveau_bo *sync;	/* what the channels report in: NV50_DISP_*_NTFY, _SEM0 */
	struct rwlock mutex;
};

static inline struct nv50_disp *
nv50_disp(struct drm_device *dev)
{
	return nouveau_display(dev)->priv;
}

/* offsets in `sync`, one page. A window has two notifiers of 16 bytes, which
 * take turns, and two semaphores of 16. */
#define NV50_DISP_CORE_NTFY		0x000	/* capabilities as well: up to 0x200 */
#define NV50_DISP_SYNC_(first, i)	((first) + (i) * 0x40)
#define NV50_DISP_BASE_NTFY(i)		(NV50_DISP_SYNC_(0x200, i) + 0x00)
#define NV50_DISP_BASE_SEM0(i)		(NV50_DISP_SYNC_(0x200, i) + 0x20)
#define NV50_DISP_OVLY_NTFY(i)		(NV50_DISP_SYNC_(0x300, i) + 0x00)
#define NV50_DISP_OVLY_SEM0(i)		(NV50_DISP_SYNC_(0x300, i) + 0x20)
#define NV50_DISP_WNDW_NTFY(i)		(NV50_DISP_SYNC_(0x400, i) + 0x00)
#define NV50_DISP_WNDW_SEM0(i)		(NV50_DISP_SYNC_(0x400, i) + 0x20)

struct nv50_chan {
	struct nvif_object user;
	struct nvif_device *device;
};

/* a channel with a command buffer */
struct nv50_dmac {
	struct nv50_chan base;
	struct nvif_push push;
	struct nvif_object sync;
	struct nvif_object vram;
	u32 cur;		/* in words */
	u32 put;
	u32 max;
};

/* an output's connection to its head: digital, analog, off the chip */
struct nv50_outp_func {
	int (*ctrl)(struct nv50_core *, int or, u32 ctrl, struct nv50_head_atom *);
	void (*get_caps)(struct nv50_disp *, struct nouveau_encoder *, int or);
};

void nv50_dmac_destroy(struct nv50_dmac *dmac);
int nv50_dmac_create(struct nouveau_drm *drm, const s32 *oclass, u8 head, void *data, u32 size, s64 syncbuf, struct nv50_dmac *dmac);
struct nouveau_encoder *nv50_real_outp(struct drm_encoder *encoder);

extern const u64 disp50xx_modifiers[];
extern const u64 disp90xx_modifiers[];
extern const u64 wndwc57e_modifiers[];
extern const u64 wndwca7e_modifiers[];
#endif
