/*
 * virtio_gpu.kmod: the display of a virtual machine and, where the host has
 * virgl, its 3D, on top of drm.kmod. The driver is Linux's
 * (fromlinux/virtio); here is the way in, the text console's picture, and
 * what happens when the device stops answering or has forgotten everything.
 *
 * Until this is loaded the display is that of the firmware (virtio-vga) or
 * of kernel/src/drivers/virtio/gpu.rs, and it is theirs again if anything
 * here fails.
 */
#include <sys/param.h>
#include <sys/systm.h>
#include <sys/device.h>
#include <sys/malloc.h>

#include <machine/bus.h>
#include <dev/pci/pcireg.h>
#include <dev/pci/pcivar.h>
#include <dev/wscons/wsconsio.h>
#include <dev/wscons/wsdisplayvar.h>
#include <dev/rasops/rasops.h>

#include <drm/clients/drm_client_setup.h>
#include <drm/drm_atomic_helper.h>
#include <drm/drm_damage_helper.h>
#include <drm/drm_drv.h>
#include <drm/drm_fb_helper.h>
#include <drm/drm_gem_framebuffer_helper.h>
#include <drm/drm_modeset_helper.h>

#include <freetnu.h>
#include "gfx.h"
#include "virtgpu_drv.h"

/* a second is one look at a device that owes an answer */
#define PATIENCE	60
/* so often it is reset before it is left alone, if they come close together */
#define RESTARTS	5
#define CLOSE_US	(600 * 1000000ULL)

struct virtio_gpu_softc {
	struct device		 sc_dev;	/* must be first */
	struct pci_attach_args	 pa;
	struct virtio_device	 vdev;
	struct drm_driver	 driver;
	struct drm_device	 drm;
	struct rasops_info	 ro;
	uint64_t		 last_restart;
	int			 tries;
	bool			 running, asleep;
};

int	drm_file_cmp(struct drm_file *, struct drm_file *);
SPLAY_PROTOTYPE(drm_file_tree, drm_file, link, drm_file_cmp);

/* there is one text console */
static struct virtio_gpu_device *console;

/* ---- the text console's picture ---- */

static const struct fb_ops fb_ops = {
	.fb_set_par	= drm_fb_helper_set_par,
	.fb_blank	= drm_fb_helper_blank,
};
static const struct drm_fb_helper_funcs fbdev_funcs = { NULL };

static const struct drm_framebuffer_funcs console_fb_funcs = {
	.create_handle	= drm_gem_fb_create_handle,
	.destroy	= drm_gem_fb_destroy,
	.dirty		= drm_atomic_helper_dirtyfb,
};

static int
fbdev_probe(struct drm_fb_helper *h, struct drm_fb_helper_surface_size *sizes)
{
	struct virtio_gpu_device *vgdev = h->dev->dev_private;
	struct virtio_gpu_softc *sc =
	    container_of(h->dev, struct virtio_gpu_softc, drm);
	struct virtio_gpu_object_params params = { 0 };
	struct drm_mode_fb_cmd2 cmd = { 0 };
	struct virtio_gpu_framebuffer *fb;
	struct virtio_gpu_object *bo;
	int error;

	cmd.width = sizes->surface_width;
	cmd.height = sizes->surface_height;
	cmd.pixel_format = DRM_FORMAT_XRGB8888;
	cmd.pitches[0] = cmd.width * 4;

	params.format = VIRTIO_GPU_FORMAT_B8G8R8X8_UNORM;
	params.width = cmd.width;
	params.height = cmd.height;
	params.size = round_page((size_t)cmd.pitches[0] * cmd.height);
	params.dumb = true;
	params.contig = true;
	if (vgdev->has_resource_blob && !vgdev->has_virgl_3d) {
		params.blob_mem = VIRTGPU_BLOB_MEM_GUEST;
		params.blob_flags = VIRTGPU_BLOB_FLAG_USE_SHAREABLE;
		params.blob = true;
	}
	error = virtio_gpu_object_create(vgdev, &params, &bo, NULL);
	if (error)
		return (error);
	virtio_gpu_notify(vgdev);
	fb = kzalloc(sizeof(*fb), GFP_KERNEL);
	if (fb == NULL) {
		drm_gem_object_put(&bo->base.base);
		return (-ENOMEM);
	}
	drm_helper_mode_fill_fb_struct(h->dev, &fb->base,
	    drm_format_info(DRM_FORMAT_XRGB8888), &cmd);
	fb->base.obj[0] = &bo->base.base;
	error = drm_framebuffer_init(h->dev, &fb->base, &console_fb_funcs);
	if (error) {
		kfree(fb);
		drm_gem_object_put(&bo->base.base);
		return (error);
	}
	h->funcs = &fbdev_funcs;
	h->fb = &fb->base;
	h->info->fbops = &fb_ops;
	drm_fb_helper_fill_info(h->info, h, sizes);
	vgdev->console = bo;

	sc->ro.ri_bits = freetnu_phystov(bo->base.pieces[0].pa);
	sc->ro.ri_depth = 32;
	sc->ro.ri_stride = cmd.pitches[0];
	sc->ro.ri_width = cmd.width;
	sc->ro.ri_height = cmd.height;
	return (0);
}

/*
 * These lines of the console's picture have changed. Not 0: later, the host
 * has not shown the last ones yet. Called by a thread of the kernel
 * (compat/gfx.rs), 60 times a second at most.
 */
static int
console_flush(int y0, int y1)
{
	struct virtio_gpu_device *vgdev = console;
	struct virtio_gpu_object_array *objs;
	struct virtio_gpu_object *bo;
	uint32_t w, h;

	if (vgdev == NULL || (bo = vgdev->console) == NULL || vgdev->lost)
		return (0);
	if (!virtio_gpu_sound(vgdev) || vgdev->vqs_released ||
	    vgdev->flushes > 1)
		return (EAGAIN);
	w = bo->params.width;
	h = bo->params.height;
	if (y0 < 0 || y0 >= y1 || y1 > h)
		return (0);
	/* (what the host has mapped it need not fetch) */
	if (!bo->guest_blob) {
		objs = virtio_gpu_array_alloc(1);
		if (objs == NULL)
			return (EAGAIN);
		virtio_gpu_array_add_obj(objs, &bo->base.base);
		virtio_gpu_cmd_transfer_to_host_2d(vgdev,
		    (uint64_t)y0 * w * 4, w, y1 - y0, 0, y0, objs, NULL);
	}
	virtio_gpu_cmd_resource_flush(vgdev, bo->hw_res_handle, 0, y0, w,
	    y1 - y0, NULL, NULL);
	virtio_gpu_notify(vgdev);
	return (0);
}

/* ---- a device that has to begin again ---- */

/*
 * What is in our memory can be told the host again; what was only there is
 * gone, and with it the 3D of the programs that are running.
 */
static void
remake(struct virtio_gpu_device *vgdev, struct virtio_gpu_object *bo)
{
	struct virtio_gpu_object_params params = bo->params;
	struct virtio_gpu_mem_entry *ents;
	unsigned int nents;

	bo->attached = bo->created = false;
	if (virtio_gpu_is_vram(bo)) {
		virtio_gpu_vram_forget(vgdev, bo);
		return;
	}
	if (params.virgl ||
	    (params.blob && params.blob_mem != VIRTGPU_BLOB_MEM_GUEST) ||
	    virtio_gpu_object_entries(vgdev, bo, &ents, &nents) != 0)
		return;
	if (params.blob)
		virtio_gpu_cmd_resource_create_blob(vgdev, bo, &params, ents,
		    nents);
	else {
		virtio_gpu_cmd_create_resource(vgdev, bo, &params, NULL, NULL);
		virtio_gpu_object_attach(vgdev, bo, ents, nents);
	}
}

static void
remake_all(struct virtio_gpu_device *vgdev)
{
	struct virtio_gpu_object *bo;
	struct virtio_gpu_fpriv *f;
	struct drm_file *file;

	if (vgdev->has_virgl_3d) {
		SPLAY_FOREACH(file, drm_file_tree, &vgdev->ddev->files) {
			if ((f = file->driver_priv) == NULL)
				continue;
			f->lost = true;
			f->context_created = false;
		}
	}
	/* (this may sleep: the ones that were looked at go to the end) */
	while (!list_empty(&vgdev->objects)) {
		bo = list_first_entry(&vgdev->objects,
		    struct virtio_gpu_object, all);
		if (bo->known == vgdev->restarts)
			break;
		bo->known = vgdev->restarts;
		list_move_tail(&bo->all, &vgdev->objects);
		if (!kref_get_unless_zero(&bo->base.base.refcount)) {
			/* it is about to go; its place in the window is free */
			if (virtio_gpu_is_vram(bo))
				virtio_gpu_vram_forget(vgdev, bo);
			continue;
		}
		remake(vgdev, bo);
		drm_gem_object_put(&bo->base.base);
	}
	virtio_gpu_notify(vgdev);
}

/* nobody waits for the device any more, and nothing new is asked of it */
static void
stop(struct virtio_gpu_device *vgdev)
{
	vgdev->resetting = vgdev->vqs_released = true;
	atomic_set(&vgdev->pending_commands, 0);
	wake_up_all(&vgdev->ctrlq.ack_queue);
	wake_up_all(&vgdev->cursorq.ack_queue);
	wake_up_all(&vgdev->resp_wq);
}

/* What was asked ends as failed. False: it does not say that it was reset. */
static bool
reset(struct virtio_gpu_device *vgdev)
{
	struct virtio_device *v = vgdev->vdev;

	stop(vgdev);
	if (virtio_reset_device(v))
		return (true);
	/* it can at least not reach our memory by itself any more */
	pci_conf_write(v->pa->pa_pc, v->pa->pa_tag, PCI_COMMAND_STATUS_REG,
	    pci_conf_read(v->pa->pa_pc, v->pa->pa_tag,
	    PCI_COMMAND_STATUS_REG) & 0xffff & ~PCI_COMMAND_MASTER_ENABLE);
	return (false);
}

/* what waited for the device to let go of it */
static void
free_zombies(struct virtio_gpu_device *vgdev)
{
	struct virtio_gpu_object *bo;
	struct list_head old;

	INIT_LIST_HEAD(&old);
	list_splice_init(&vgdev->zombies, &old);
	while (!list_empty(&old)) {
		bo = list_first_entry(&old, struct virtio_gpu_object, all);
		if (virtio_gpu_is_vram(bo))
			virtio_gpu_vram_forget(vgdev, bo);
		virtio_gpu_cleanup_object(bo);
	}
}

/*
 * The device is not started again. If it was reset for certain (`off'), what
 * programs close is theirs no longer and the kernel's again; otherwise it may
 * still write to that memory, which is lost then.
 */
static void
give_up(struct virtio_gpu_device *vgdev, bool off)
{
	struct virtio_gpu_object *bo;

	vgdev->lost = true;
	vgdev->off = off;
	virtio_gpu_reclaim_vbufs(vgdev);
	if (!off)
		return;
	list_for_each_entry(bo, &vgdev->objects, all)
		if (virtio_gpu_is_vram(bo))
			virtio_gpu_vram_forget(vgdev, bo);
	free_zombies(vgdev);
}

/*
 * Reset the device and tell it everything again. `display': also what is on
 * the screens (after a suspend DRM does that).
 */
static bool
start_again(struct virtio_gpu_device *vgdev, bool display)
{
	struct virtio_device *v = vgdev->vdev;
	struct drm_device *dev = vgdev->ddev;
	struct drm_atomic_state *state = NULL;
	u64 features = v->features;
	bool good;

	if (!reset(vgdev)) {
		give_up(vgdev, false);
		return (false);
	}
	vgdev->restarter = curproc;
	virtio_gpu_reclaim_vbufs(vgdev);
	/* (this ends commits under way: what they ask goes nowhere) */
	if (display && drm_drv_uses_atomic_modeset(dev)) {
		state = drm_atomic_helper_suspend(dev);
		if (IS_ERR(state))
			state = NULL;
	}

	vgdev->restarts++;
	good = virtio_negotiate(v, features) == 0 && v->features == features &&
	    virtio_restart_vqs(v) == 0;
	if (good) {
		virtio_device_ready(v);
		vgdev->vqs_released = vgdev->resetting = false;
		vgdev->silent = vgdev->cursor_silent = 0;
		free_zombies(vgdev);
		remake_all(vgdev);
		if (vgdev->num_scanouts > 0) {
			if (vgdev->has_edid)
				virtio_gpu_cmd_get_edids(vgdev);
			virtio_gpu_cmd_get_display_info(vgdev);
			virtio_gpu_notify(vgdev);
		}
	} else
		give_up(vgdev, reset(vgdev));
	if (state != NULL && drm_atomic_helper_resume(dev, state) != 0)
		printf("%s: the picture does not come back\n", v->name);
	vgdev->restarter = NULL;
	return (good);
}

static bool
idle(struct virtqueue *vq)
{
	return (vq->num_free == virtqueue_max_pieces(vq));
}

/*
 * One more look at a device that owes an answer. True: it is dead. A host
 * that only has requests with a fence may have long work to do, and says so
 * when it is asked. What is asked without a fence it does in the order it
 * comes: one that is still open when a later one was answered is forgotten.
 */
static bool
dead(struct virtio_gpu_device *vgdev)
{
	struct virtio_gpu_vbuffer *old;

	vgdev->looks++;
	if (idle(vgdev->ctrlq.vq) || vgdev->answered != vgdev->answered_before)
		vgdev->silent = 0;
	else
		vgdev->silent++;
	vgdev->answered_before = vgdev->answered;
	if (idle(vgdev->cursorq.vq) ||
	    vgdev->cursor_answered != vgdev->cursor_answered_before)
		vgdev->cursor_silent = 0;
	else
		vgdev->cursor_silent++;
	vgdev->cursor_answered_before = vgdev->cursor_answered;

	if (vgdev->cursor_silent >= vgdev->patience)
		return (true);
	if (list_empty(&vgdev->plain)) {
		if (vgdev->silent > vgdev->patience / 4)
			virtio_gpu_cmd_ask(vgdev);
		/* (without memory it was not asked) */
		return (list_empty(&vgdev->plain) &&
		    vgdev->silent >= vgdev->patience);
	}
	old = list_first_entry(&vgdev->plain, struct virtio_gpu_vbuffer, list);
	return (vgdev->looks - old->sent >= vgdev->patience &&
	    (vgdev->silent >= vgdev->patience ||
	    (int32_t)(vgdev->newest - old->seqno) > 0));
}

/*
 * There may be more to tell a host that was just reset than it has room for.
 * Whoever does that has to see for himself that it is dead: the watch waits
 * for him. The next watch resets it again.
 */
void
virtio_gpu_watch_waiting(struct virtio_gpu_device *vgdev)
{
	if (vgdev->restarter != curproc || vgdev->resetting)
		return;
	queue_work(vgdev->answers, &vgdev->ctrlq.dequeue_work);
	queue_work(vgdev->answers, &vgdev->cursorq.dequeue_work);
	if (dead(vgdev)) {
		vgdev->vdev->why = "does not answer";
		vgdev->vdev->broken = true;
		virtio_gpu_watch(vgdev, HZ);
	}
}

/*
 * Once a second while the host owes an answer. It also takes the answers
 * whose interrupt was lost.
 */
static void
watch(struct work_struct *work)
{
	struct virtio_gpu_device *vgdev =
	    container_of(work, struct virtio_gpu_device, watch.work);
	struct virtio_gpu_softc *sc =
	    container_of(vgdev->ddev, struct virtio_gpu_softc, drm);
	struct virtio_device *v = vgdev->vdev;
	const char *why = NULL;
	uint64_t now;

	vgdev->watched = false;
	if (vgdev->restarter != NULL) {
		/* (after a suspend: that is not done here) */
		virtio_gpu_watch(vgdev, HZ);
		return;
	}
	if (vgdev->vqs_released || vgdev->lost || sc->asleep)
		return;
	if (v->broken)
		why = v->why;
	else if (virtio_needs_reset(v))
		why = "asks for a reset";
	else if (dead(vgdev))
		why = "does not answer";
	else if (idle(vgdev->ctrlq.vq) && idle(vgdev->cursorq.vq))
		return;
	if (why == NULL) {
		queue_work(vgdev->answers, &vgdev->ctrlq.dequeue_work);
		queue_work(vgdev->answers, &vgdev->cursorq.dequeue_work);
		virtio_gpu_watch(vgdev, HZ);
		return;
	}

	now = freetnu_uptime_us();
	if (now - sc->last_restart > CLOSE_US)
		sc->tries = 0;
	sc->last_restart = now;
	if (++sc->tries > RESTARTS) {
		printf("%s: the host %s again: the display stops\n", v->name,
		    why);
		give_up(vgdev, reset(vgdev));
		return;
	}
	printf("%s: the host %s: the device is started again%s\n", v->name,
	    why, vgdev->has_virgl_3d ? " (3D programs that run end)" : "");
	if (!start_again(vgdev, true))
		printf("%s: it does not come back\n", v->name);
}

void
virtio_gpu_watch_init(struct virtio_gpu_device *vgdev)
{
	INIT_DELAYED_WORK(&vgdev->watch, watch);
	vgdev->patience = MAX(2,
	    freetnu_option_or("virtio_gpu.wait", PATIENCE));
}

void
virtio_gpu_watch(struct virtio_gpu_device *vgdev, int ticks)
{
	if (vgdev->watched && ticks > 0)
		return;
	vgdev->watched = true;
	queue_delayed_work(vgdev->watcher, &vgdev->watch, ticks);
}

/* ---- attaching ---- */

static void
config_changed(struct virtio_device *v)
{
	struct drm_device *dev = v->priv;
	struct virtio_gpu_device *vgdev = dev->dev_private;

	if (vgdev == NULL || vgdev->vqs_released)
		return;
	schedule_work(&vgdev->config_changed_work);
	virtio_gpu_watch(vgdev, HZ);
}

static const struct drm_driver virtio_gpu_driver = {
	.driver_features = DRIVER_MODESET | DRIVER_GEM | DRIVER_RENDER |
	    DRIVER_ATOMIC | DRIVER_SYNCOBJ | DRIVER_SYNCOBJ_TIMELINE |
	    DRIVER_CURSOR_HOTSPOT,
	.open		= virtio_gpu_driver_open,
	.postclose	= virtio_gpu_driver_postclose,
	.mmap		= drm_gem_mmap,
	.dumb_create	= virtio_gpu_mode_dumb_create,
	.fbdev_probe	= fbdev_probe,
	.gem_create_object = virtio_gpu_create_object,
	.gem_fault	= virtio_gpu_gem_fault,
	.ioctls		= virtio_gpu_ioctls,
	.num_ioctls	= DRM_VIRTIO_NUM_IOCTLS,
	.name		= DRIVER_NAME,
	.desc		= DRIVER_DESC,
	.major		= DRIVER_MAJOR,
	.minor		= DRIVER_MINOR,
	.patchlevel	= DRIVER_PATCHLEVEL,
	.release	= virtio_gpu_release,
};

static int
virtio_gpu_match(struct device *parent, void *match, void *aux)
{
	struct pci_attach_args *pa = aux;

	return (PCI_VENDOR(pa->pa_id) == 0x1af4 &&
	    PCI_PRODUCT(pa->pa_id) == 0x1050 ? 20 : 0);
}

static void
virtio_gpu_attach(struct device *parent, struct device *self, void *aux)
{
	struct virtio_gpu_softc *sc = (struct virtio_gpu_softc *)self;
	struct virtio_device *v = &sc->vdev;
	struct virtio_gpu_device *vgdev;
	struct drm_device *dev;
	int error;

	sc->pa = *(struct pci_attach_args *)aux;
	printf("\n");
	freetnu_gfx_virtio(sc->pa.pa_bus, sc->pa.pa_device,
	    sc->pa.pa_function);
	if (virtio_open(v, &sc->pa, self->dv_xname) != 0)
		return;
	/* virgl=0: only the display, for programs that fail with the 3D */
	error = virtio_negotiate(v, 1ULL << VIRTIO_GPU_F_EDID |
	    1ULL << VIRTIO_GPU_F_RESOURCE_BLOB |
	    (freetnu_option_or("virgl", 1) == 0 ? 0 :
	    1ULL << VIRTIO_GPU_F_VIRGL | 1ULL << VIRTIO_GPU_F_CONTEXT_INIT));
	if (error != 0) {
		printf("%s: the device refuses this driver\n",
		    self->dv_xname);
		return;
	}
	/* a render node says that there is 3D: programs believe it */
	sc->driver = virtio_gpu_driver;
	if (!virtio_has_feature(v, VIRTIO_GPU_F_VIRGL))
		sc->driver.driver_features &= ~DRIVER_RENDER;
	dev = drm_attach_pci(&sc->driver, &sc->pa, 0, 1, self, &sc->drm);
	if (dev == NULL)
		goto fail;
	dev->dev_private = NULL;
	v->priv = dev;
	v->config_changed = config_changed;
	if (virtio_interrupts(v) != 0) {
		printf("%s: no interrupt\n", self->dv_xname);
		goto fail;
	}
	error = virtio_gpu_init(v, dev);
	if (error == 0) {
		vgdev = dev->dev_private;
		/* (it was asked for its screens and given five seconds) */
		/* (programs ask for the capabilities before anything else) */
		if (vgdev->has_virgl_3d && vgdev->num_capsets == 0) {
			printf("%s: the host does not say what its 3D can "
			    "do: it is not used\n", self->dv_xname);
			vgdev->has_virgl_3d = false;
			dev->driver_features &= ~DRIVER_RENDER;
		}
		error = vgdev->display_info_pending ? -ETIMEDOUT :
		    drm_dev_register(dev, 0);
		if (error != 0)
			virtio_gpu_deinit(dev);
	}
	if (error != 0) {
		printf("%s: the driver did not start (error %d)\n",
		    self->dv_xname, -error);
		/* (without this it is not taken for a card: card_found) */
		dev->dev_private = NULL;
		virtio_interrupts_end(v);
		goto fail;
	}
	sc->running = true;
	drm_client_setup(dev, NULL);
	if (sc->ro.ri_bits != NULL) {
		console = vgdev;
		rasops_init(&sc->ro, 160, 160);
		freetnu_gfx_flusher(console_flush);
	}
	return;
fail:
	virtio_reset_device(v);
}

/*
 * Suspend. In idle the device keeps everything; after a suspend to RAM it
 * begins again. (With 3D there is none: drivers/gpu.rs, outlives_s3.)
 */
static int
virtio_gpu_activate(struct device *self, int act)
{
	struct virtio_gpu_softc *sc = (struct virtio_gpu_softc *)self;
	struct virtio_gpu_device *vgdev = sc->drm.dev_private;
	int error = 0;

	if (!sc->running)
		return (0);
	switch (act) {
	case DVACT_QUIESCE:
		error = config_activate_children(self, act);
		if (error == 0)
			error = -drm_mode_config_helper_suspend(&sc->drm);
		if (error == 0) {
			wait_event_timeout(vgdev->ctrlq.ack_queue,
			    idle(vgdev->ctrlq.vq), 2 * HZ);
			sc->asleep = true;
		} else
			config_activate_children(self, DVACT_WAKEUP);
		break;
	case DVACT_WAKEUP:
		if (!sc->asleep)
			break;
		sc->asleep = false;
		if (!vgdev->lost && !virtio_device_is_ready(&sc->vdev) &&
		    !start_again(vgdev, false))
			printf("%s: it does not come back\n", self->dv_xname);
		drm_mode_config_helper_resume(&sc->drm);
		error = config_activate_children(self, act);
		break;
	}
	return (error);
}

static const struct cfattach virtio_gpu_ca = {
	sizeof(struct virtio_gpu_softc), virtio_gpu_match, virtio_gpu_attach,
	NULL, virtio_gpu_activate
};
static struct cfdriver virtio_gpu_cd = { NULL, "virtio_gpu", DV_DULL };

int
kmod_init(void)
{
	return (freetnu_gfx_attach(&virtio_gpu_ca, &virtio_gpu_cd,
	    "virtio_gpu"));
}
