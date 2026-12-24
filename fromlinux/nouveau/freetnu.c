/*
 * FreeTNU: what nouveau finds elsewhere in Linux: the machine's ACPI methods,
 * a tree of ranges, the text console on its screen, and the converters of
 * old cards' outputs, which are not driven.
 * BSD 2-Clause license, see LICENSE.
 */
#include "nouveau_drv.h"
#include "nouveau_bo.h"
#include "nouveau_gem.h"
#include "nouveau_connector.h"
#include "nouveau_encoder.h"

#include <drm/drm_client.h>
#include <drm/drm_fb_helper.h>
#include <drm/drm_fourcc.h>

#include <nvkm/subdev/acr.h>
#include <nvkm/subdev/clk.h>
#include <nvkm/subdev/instmem.h>
#include <nvkm/subdev/ltc.h>
#include <nvkm/subdev/pmu.h>
#include <nvkm/subdev/volt.h>

#include <dev/wscons/wsconsio.h>
#include <dev/wscons/wsdisplayvar.h>
#include <dev/rasops/rasops.h>

/* ---- ACPI ---- */

struct acpi_call {		/* kernel/src/drivers/pcipower.rs; the arguments, in this order */
	const uint8_t *guid;	/* 16 bytes, or NULL */
	uint32_t ints[3];
	int n;			/* how many of them */
	const uint8_t *data;	/* a buffer, or NULL */
	int len;
	int data_is_int;
	int up;
	uint32_t child, child_mask;	/* mask: the device below with this _ADR */
};
int freetnu_acpi_call(int bus, int dev, int func, const char *method,
    const struct acpi_call *, void *out, int room);

static int
ask(struct device *dev, const char *method, const struct acpi_call *c, void *out, int room)
{
	struct pci_dev *pdev = to_pci_dev(dev);

	return freetnu_acpi_call(pdev->bus->number, PCI_SLOT(pdev->devfn), PCI_FUNC(pdev->devfn),
	    method, c, out, room);
}

int
nouveau_acpi_get(struct device *dev, const char *method, void *out, int room)
{
	struct acpi_call c = { };

	return ask(dev, method, &c, out, room);
}

bool
nouveau_acpi_has(struct device *dev, const char *method)
{
	struct acpi_call c = { };
	u8 b[64];

	/* a method that wants arguments fails without them, but it is there */
	return ask(dev, method ? method : "_ADR", &c, b, sizeof(b)) != -2;
}

int
nouveau_acpi_dsm(struct device *dev, const u8 guid[16], u32 rev, u32 f, const void *in, int len, void *out, int room)
{
	struct acpi_call c = { .guid = guid, .ints = { rev, f }, .n = 2, .data = in, .len = len };

	return ask(dev, "_DSM", &c, out, room);
}

/* function 0 answers with a bit for each there is */
bool
nouveau_acpi_dsm_has(struct device *dev, const u8 guid[16], u32 rev, u32 f)
{
	u8 none[4] = { }, bits[16] = { };
	int n = nouveau_acpi_dsm(dev, guid, rev, 0, none, sizeof(none), bits, sizeof(bits));

	return n > (int)(f / 8) && (bits[0] & 1) && (bits[f / 8] >> (f % 8) & 1);
}

int
nouveau_acpi_screen(struct device *dev, u32 id, const char *method, u32 arg, u32 *out)
{
	struct acpi_call c = { .ints = { arg }, .n = 1, .child = id, .child_mask = 0xffffffff };
	u32 v;

	if (ask(dev, method, &c, &v, sizeof(v)) != sizeof(v))
		return -ENODEV;
	*out = v;
	return 0;
}

int
nouveau_acpi_rom(struct device *dev, void *to, u32 offset, u32 length)
{
	struct acpi_call c = { .ints = { offset, length }, .n = 2 };

	return ask(dev, "_ROM", &c, to, length);
}

/* ---- ranges ---- */

struct maple_range {
	struct list_head head;
	unsigned long first, last;
	void *entry;
};

/* the first one that ends at `at` or after */
static struct maple_range *
range_from(struct maple_tree *t, unsigned long at)
{
	struct maple_range *r;

	list_for_each_entry(r, &t->all, head)
		if (r->last >= at)
			return r;
	return NULL;
}

/* what holds index; if nothing does, index..last becomes the gap around it */
void *
mas_walk(struct ma_state *mas)
{
	struct maple_range *r = range_from(mas->tree, mas->index), *before;

	if (r && r->first <= mas->index) {
		mas->index = r->first;
		mas->last = r->last;
		mas->found = true;
		return r->entry;
	}
	mas->last = r ? r->first - 1 : ULONG_MAX;
	before = r ? list_entry(r->head.prev, struct maple_range, head) :
		     list_entry(mas->tree->all.prev, struct maple_range, head);
	mas->index = &before->head == &mas->tree->all ? 0 : before->last + 1;
	mas->found = false;
	return NULL;
}

/* the first at index or after, then the next one of each call */
void *
mas_find(struct ma_state *mas, unsigned long max)
{
	struct maple_range *r;

	if (mas->found) {
		if (mas->last >= max)
			return NULL;
		mas->index = mas->last + 1;
	}
	r = range_from(mas->tree, mas->index);
	if (!r || r->first > max)
		return NULL;
	mas->index = r->first;
	mas->last = r->last;
	mas->found = true;
	return r->entry;
}

void *
mas_erase(struct ma_state *mas)
{
	struct maple_range *r = range_from(mas->tree, mas->index);
	void *entry;

	if (!r || r->first > mas->index)
		return NULL;
	entry = r->entry;
	mas->last = r->last;
	list_del(&r->head);
	kfree(r);
	return entry;
}

/* index..last must be free, as mas_walk said */
int
mas_store_gfp(struct ma_state *mas, void *entry, gfp_t gfp)
{
	struct maple_range *next = range_from(mas->tree, mas->index), *r;

	if (WARN_ON(next && next->first <= mas->last))
		return -EEXIST;
	r = kzalloc(sizeof(*r), gfp);
	if (!r)
		return -ENOMEM;
	r->first = mas->index;
	r->last = mas->last;
	r->entry = entry;
	list_add_tail(&r->head, next ? &next->head : &mas->tree->all);
	return 0;
}

void
__mt_destroy(struct maple_tree *t)
{
	struct maple_range *r, *next;

	list_for_each_entry_safe(r, next, &t->all, head) {
		list_del(&r->head);
		kfree(r);
	}
}

/* ---- the text console ---- */

static const struct fb_ops nouveau_fbdev_ops = {
	DRM_FB_HELPER_DEFAULT_OPS,
};
static const struct drm_fb_helper_funcs nouveau_fbdev_funcs = { };
struct rasops_info *nouveau_rasops(struct drm_device *);

int
nouveau_fbdev_probe(struct drm_fb_helper *helper, struct drm_fb_helper_surface_size *sizes)
{
	struct drm_client_dev *client = &helper->client;
	struct drm_client_buffer *b;
	struct nouveau_bo *nvbo;
	struct rasops_info *ri = nouveau_rasops(helper->dev);
	struct fb_info *info = helper->info;
	int ret;

	b = drm_client_framebuffer_create(client, sizes->surface_width, sizes->surface_height,
	    drm_driver_legacy_fb_format(client->dev, sizes->surface_bpp, sizes->surface_depth));
	if (IS_ERR(b))
		return PTR_ERR(b);
	nvbo = nouveau_gem_object(b->gem);
	ret = nouveau_bo_pin(nvbo, NOUVEAU_GEM_DOMAIN_VRAM, true);
	if (ret == 0) {
		ret = nouveau_bo_map(nvbo);
		if (ret)
			nouveau_bo_unpin(nvbo);
	}
	if (ret) {
		drm_client_buffer_delete(b);
		return ret;
	}
	helper->funcs = &nouveau_fbdev_funcs;
	helper->buffer = b;
	helper->fb = b->fb;
	info->fbops = &nouveau_fbdev_ops;
	drm_fb_helper_fill_info(info, helper, sizes);
	info->screen_base = nvbo_kmap_obj_iovirtual(nvbo);
	info->screen_size = nvbo->bo.base.size;
	memset_io(info->screen_base, 0, info->screen_size);

	ri->ri_bits = info->screen_base;
	ri->ri_depth = b->fb->format->cpp[0] * 8;
	ri->ri_stride = b->fb->pitches[0];
	ri->ri_width = sizes->fb_width;
	ri->ri_height = sizes->fb_height;
	switch (b->fb->format->format) {
	case DRM_FORMAT_XRGB8888:
		ri->ri_rnum = ri->ri_gnum = ri->ri_bnum = 8;
		ri->ri_rpos = 16;
		ri->ri_gpos = 8;
		ri->ri_bpos = 0;
		break;
	case DRM_FORMAT_RGB565:
		ri->ri_rnum = ri->ri_bnum = 5;
		ri->ri_gnum = 6;
		ri->ri_rpos = 11;
		ri->ri_gpos = 5;
		ri->ri_bpos = 0;
		break;
	}
	return 0;
}

/* ---- not driven here ---- */

int
nouveau_i2c_encoder_init(struct drm_device *dev, struct nouveau_i2c_encoder *encoder,
			 struct i2c_adapter *adap, const struct i2c_board_info *info)
{
	return -ENODEV;
}

bool
nouveau_i2c_encoder_mode_fixup(struct drm_encoder *encoder, const struct drm_display_mode *mode,
			       struct drm_display_mode *adjusted_mode)
{
	return false;
}

enum drm_connector_status
nouveau_i2c_encoder_detect(struct drm_encoder *encoder, struct drm_connector *connector)
{
	return connector_status_disconnected;
}

void nouveau_i2c_encoder_save(struct drm_encoder *encoder) { }
void nouveau_i2c_encoder_restore(struct drm_encoder *encoder) { }

/* the parts of Tegra, and what signs firmware on Ampere without the GSP */
#define ABSENT(name, type)						\
int name(struct nvkm_device *, enum nvkm_subdev_type, int, struct type **); \
int									\
name(struct nvkm_device *device, enum nvkm_subdev_type t, int inst, struct type **p) \
{									\
	return -ENODEV;							\
}
ABSENT(ga102_acr_new, nvkm_acr)
ABSENT(gm20b_acr_new, nvkm_acr)
ABSENT(gp10b_acr_new, nvkm_acr)
ABSENT(gm20b_pmu_new, nvkm_pmu)
ABSENT(gp10b_pmu_new, nvkm_pmu)
ABSENT(gk20a_pmu_new, nvkm_pmu)
ABSENT(gk20a_clk_new, nvkm_clk)
ABSENT(gm20b_clk_new, nvkm_clk)
ABSENT(gk20a_volt_new, nvkm_volt)
ABSENT(gm20b_volt_new, nvkm_volt)
ABSENT(gk20a_instmem_new, nvkm_instmem)
ABSENT(gp10b_ltc_new, nvkm_ltc)

/* a sensor on a bus of the card: the card's own is used */
struct nvkm_therm;
void nvkm_therm_ic_ctor(struct nvkm_therm *);
void nvkm_therm_ic_ctor(struct nvkm_therm *therm) { }

/* the legacy VGA registers stay with who has them; no switch between cards */
void nouveau_vga_init(struct nouveau_drm *drm) { }
void nouveau_vga_fini(struct nouveau_drm *drm) { }
