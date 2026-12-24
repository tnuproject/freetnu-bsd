/*
 * The glue of the drivers taken from Linux (fromlinux/), compiled into each
 * of their images: finding the card behind a `struct device`, its interrupt,
 * the console and the backlight, and the functions of Linux that OpenBSD's
 * DRM does not have because none of its drivers calls them.
 */
#include <sys/param.h>
#include <sys/systm.h>
#include <sys/device.h>
#include <sys/malloc.h>

#include <machine/bus.h>
#include <dev/pci/pcireg.h>
#include <dev/pci/pcivar.h>
#include <dev/ic/mc6845reg.h>
#include <dev/ic/pcdisplayvar.h>
#include <dev/ic/vgareg.h>
#include <dev/ic/vgavar.h>
#include <dev/wscons/wsconsio.h>
#include <dev/wscons/wsdisplayvar.h>
#include <dev/rasops/rasops.h>

#include <linux/backlight.h>
#include <linux/delay.h>
#include <linux/pci.h>
#include <linux/sched.h>
#include <linux/wait.h>
#include <drm/drm_connector.h>
#include <drm/drm_device.h>
#include <drm/drm_drv.h>
#include <drm/drm_property.h>

#include <freetnu.h>
#include "gfx.h"
#include "linux_drm.h"

static struct linux_card *cards;

struct pci_dev *freetnu_to_pci_dev(struct device *);
void __iomem *freetnu_ioremap_wc(phys_addr_t, size_t);
long wait_woken(struct wait_queue_entry *, unsigned int, long);

/* a driver has its softc in hand, or the drm device below it */
struct pci_dev *
freetnu_to_pci_dev(struct device *dev)
{
	struct linux_card *c;

	for (c = cards; c != NULL; c = c->next)
		if (dev == c->dev || dev->dv_parent == c->dev)
			return (c->pdev);
	panic("%s: not a card of this driver", dev->dv_xname);
}

int
linux_card_primary(struct pci_attach_args *pa)
{
	pcireg_t on = PCI_COMMAND_IO_ENABLE | PCI_COMMAND_MEM_ENABLE;

	return (PCI_CLASS(pa->pa_class) == PCI_CLASS_DISPLAY &&
	    PCI_SUBCLASS(pa->pa_class) == PCI_SUBCLASS_DISPLAY_VGA &&
	    (pci_conf_read(pa->pa_pc, pa->pa_tag, PCI_COMMAND_STATUS_REG) &
	    on) == on);
}

void
linux_card_add(struct linux_card *c)
{
	c->next = cards;
	cards = c;
}

int
linux_card_interrupt(struct linux_card *c, int (*handler)(void *), void *arg)
{
	struct pci_attach_args *pa = c->pa;
	pci_intr_handle_t ih;

	if (pci_intr_map_msi(pa, &ih) != 0 && pci_intr_map(pa, &ih) != 0) {
		printf("%s: couldn't map interrupt\n", c->dev->dv_xname);
		return (ENXIO);
	}
	printf("%s: %s\n", c->dev->dv_xname, pci_intr_string(pa->pa_pc, ih));
	c->irq = pci_intr_establish(pa->pa_pc, ih, IPL_TTY, handler, arg,
	    c->dev->dv_xname);
	if (c->irq == NULL) {
		printf("%s: couldn't establish interrupt\n", c->dev->dv_xname);
		return (ENXIO);
	}
	return (0);
}

/* ---- the console and the backlight ---- */

static int
card_ioctl(void *v, u_long cmd, caddr_t data, int flag, struct proc *p)
{
	struct linux_card *c = v;
	struct wsdisplay_param *dp = (struct wsdisplay_param *)data;
	struct backlight_device *bd = c->backlight;

	if (bd == NULL || (cmd != WSDISPLAYIO_GETPARAM &&
	    cmd != WSDISPLAYIO_SETPARAM) ||
	    dp->param != WSDISPLAYIO_PARAM_BRIGHTNESS)
		return (-1);
	if (cmd == WSDISPLAYIO_GETPARAM) {
		dp->min = 0;
		dp->max = bd->props.max_brightness;
		dp->curval = bd->ops->get_brightness ?
		    bd->ops->get_brightness(bd) : bd->props.brightness;
		return (dp->max > dp->min ? 0 : -1);
	}
	if (dp->curval < 0 || dp->curval > bd->props.max_brightness)
		return (-1);
	bd->props.brightness = dp->curval;
	backlight_update_status(bd);
	return (0);
}

static const struct wsdisplay_accessops card_ops = { .ioctl = card_ioctl };

/* the connector's "Backlight" property is how the DRM core sets it */
static void
find_backlight(struct linux_card *c)
{
	struct drm_connector_list_iter it;
	struct drm_connector *con;

	drm_connector_list_iter_begin(c->drm, &it);
	drm_for_each_connector_iter(con, &it) {
		struct backlight_device *bd = con->backlight_device;

		if (con->registration_state != DRM_CONNECTOR_REGISTERED ||
		    bd == NULL)
			continue;
		if (con->backlight_property == NULL) {
			c->drm->registered = false;
			con->registration_state = DRM_CONNECTOR_UNREGISTERED;
			con->backlight_property = drm_property_create_range(
			    c->drm, 0, "Backlight", 0,
			    bd->props.max_brightness);
			drm_object_attach_property(&con->base,
			    con->backlight_property, bd->props.brightness);
			con->registration_state = DRM_CONNECTOR_REGISTERED;
			c->drm->registered = true;
		}
		if (c->backlight == NULL)
			c->backlight = bd;
	}
	drm_connector_list_iter_end(&it);
}

void
linux_card_console(struct linux_card *c)
{
	struct wsemuldisplaydev_attach_args aa;

	/* a card for computing, or its display fused off */
	if (!drm_core_check_feature(c->drm, DRIVER_MODESET)) {
		printf("%s: no display\n", c->dev->dv_xname);
		return;
	}
	if (c->backlight == NULL)
		find_backlight(c);
	memset(&aa, 0, sizeof(aa));
	aa.accessops = &card_ops;
	aa.accesscookie = c;
	config_found_sm(c->dev, &aa, wsemuldisplaydevprint,
	    wsemuldisplaydevsubmatch);
	if (c->ro == NULL || c->ro->ri_bits == NULL) {
		printf("%s: no screen for the console\n", c->dev->dv_xname);
		return;
	}
	printf("%s: %dx%d, %dbpp\n", c->dev->dv_xname, c->ro->ri_width,
	    c->ro->ri_height, c->ro->ri_depth);
	c->ro->ri_flg = RI_CENTER | RI_WRONLY | RI_VCONS | RI_CLEAR;
	rasops_init(c->ro, 160, 160);
}

/* ---- functions of Linux ---- */

void __iomem *
freetnu_ioremap_wc(phys_addr_t pa, size_t len)
{
	bus_space_tag_t t = cards->pa->pa_memt;
	bus_space_handle_t h;

	if (len == 0 || bus_space_map(t, pa, len,
	    BUS_SPACE_MAP_LINEAR | BUS_SPACE_MAP_PREFETCHABLE, &h) != 0)
		return (NULL);
	return (bus_space_vaddr(t, h));
}

long
wait_woken(struct wait_queue_entry *w, unsigned int state, long timeout)
{
	set_current_state(state);
	if ((w->flags & WQ_FLAG_WOKEN) == 0)
		timeout = schedule_timeout(timeout);
	__set_current_state(TASK_RUNNING);
	w->flags &= ~WQ_FLAG_WOKEN;
	smp_mb();
	return (timeout);
}
