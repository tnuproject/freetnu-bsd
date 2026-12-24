/*
 * FreeTNU: the state of a head, a window and the outputs, now and next
 * Written from how nouveau uses it. BSD 2-Clause license, see LICENSE.
 */
#ifndef _FREETNU_NOUVEAU_DISPNV50_ATOM_H
#define _FREETNU_NOUVEAU_DISPNV50_ATOM_H
#include <drm/drm_atomic.h>
#include <drm/drm_crtc.h>
#include <drm/drm_plane.h>
#include "crc.h"

struct drm_encoder;
struct drm_color_lut;

struct nv50_atom {
	struct drm_atomic_state state;
	struct list_head outp;		/* struct nv50_outp_atom */
	bool lock_core;
	bool flush_disable;
};
#define nv50_atom(p)		container_of((p), struct nv50_atom, state)

/* what of a head is to be programmed, or taken away */
union nv50_head_atom_mask {
	struct {
		bool olut:1;
		bool core:1;
		bool curs:1;
		bool view:1;
		bool mode:1;
		bool base:1;
		bool ovly:1;
		bool dither:1;
		bool procamp:1;
		bool crc:1;
		bool or:1;
	};
	u16 mask;
};

struct nv50_head_atom {
	struct drm_crtc_state state;

	struct {
		u32 mask;	/* windows that show something */
		u32 owned;	/* windows that are this head's */
		u32 olut;	/* windows that need the output table */
	} wndw;

	struct {
		u16 iW, iH;	/* before scaling */
		u16 oW, oH;	/* after */
	} view;

	struct nv50_head_mode {
		bool interlace;
		u32 clock;
		struct {
			u16 active, synce, blanke, blanks;
		} h;
		struct {
			u32 active;
			u16 synce, blanke, blanks, blank2s, blank2e, blankus;
		} v;
	} mode;

	struct {
		bool visible;
		u32 handle;
		u64 offset;
		u8 buffer;
		u8 mode;
		u8 range;
		u8 output_mode;
		u16 size;
		void (*load)(struct drm_color_lut *, int size, void __iomem *);
	} olut;

	struct {
		bool visible;
		u32 handle;
		u64 offset;
		u8 format;
		u8 kind;
		u8 layout;
		u8 blockh;
		u16 blocks;
		u32 pitch;
		u16 x, y, w, h;
	} core;

	struct {
		bool visible;
		u32 handle;
		u64 offset;
		u8 layout;
		u8 format;
	} curs;

	struct {
		u8 depth;
		u8 cpp;
		u16 x, y, w, h;
	} base;

	struct {
		u8 cpp;
	} ovly;

	struct {
		u8 enable;
		u8 bits;
		u8 mode;
	} dither;

	struct {
		struct {
			u16 cos, sin;
		} sat;
	} procamp;

	struct {
		u8 nhsync;
		u8 nvsync;
		u8 depth;
		u8 crc_raster;
		u8 bpc;
	} or;

	struct nv50_crc_atom crc;

	/* DisplayPort with several streams */
	struct {
		int pbn;
		u8 tu;
	} dp;

	union nv50_head_atom_mask set, clr;
};
#define nv50_head_atom(p)	container_of((p), struct nv50_head_atom, state)

static inline struct nv50_head_atom *
nv50_head_atom_get(struct drm_atomic_state *state, struct drm_crtc *crtc)
{
	struct drm_crtc_state *next = drm_atomic_get_crtc_state(state, crtc);

	return IS_ERR(next) ? (void *)next : nv50_head_atom(next);
}

static inline struct nv50_head_atom *
nv50_head_atom_get_new(struct drm_atomic_state *state, struct drm_crtc *crtc)
{
	struct drm_crtc_state *next = drm_atomic_get_new_crtc_state(state, crtc);

	return next ? nv50_head_atom(next) : NULL;
}

/* an output that starts or stops with this change */
struct nv50_outp_atom {
	struct list_head head;		/* in nv50_atom.outp */
	struct drm_encoder *encoder;
	bool disabled;			/* done in this change: */
	bool enabled;
	union nv50_outp_atom_mask {
		struct {
			bool ctrl:1;
		};
		u8 mask;
	} set, clr;
};

union nv50_wndw_atom_mask {
	struct {
		bool ntfy:1;
		bool sema:1;
		bool xlut:1;
		bool csc:1;
		bool image:1;
		bool scale:1;
		bool point:1;
		bool blend:1;
	};
	u8 mask;
};

struct nv50_wndw_atom {
	struct drm_plane_state state;
	struct drm_property_blob *ilut;
	bool visible;

	struct {
		u32 handle;
		u16 offset;
		bool awaken;
	} ntfy;

	struct {
		u32 handle;
		u16 offset;
		u32 acquire;
		u32 release;
	} sema;

	struct {
		u32 handle;
		struct {
			u8 buffer;
			u8 enable;
			u8 mode;
			u8 range;
			u8 output_mode;
			u16 size;
			u32 offset;
			void (*load)(struct drm_color_lut *, int size, void __iomem *);
		} i;
	} xlut;

	struct {
		u32 matrix[12];
		bool valid;
	} csc;

	struct {
		u8 mode;
		u8 interval;
		u8 colorspace;
		u8 format;
		u8 kind;
		u8 layout;
		u8 blockh;
		u16 w, h;
		u16 blocks[3];
		u32 pitch[3];
		u32 handle[6];
		u64 offset[6];
	} image;

	/* compared byte by byte: no holes in these three */
	struct {
		u16 sx, sy, sw, sh, dw, dh;
	} scale;

	struct {
		u16 x, y;
	} point;

	struct {
		u8 depth;
		u8 k1;
		u8 src_color;
		u8 dst_color;
	} blend;

	union nv50_wndw_atom_mask set, clr;
};
#define nv50_wndw_atom(p)	container_of((p), struct nv50_wndw_atom, state)
#endif
