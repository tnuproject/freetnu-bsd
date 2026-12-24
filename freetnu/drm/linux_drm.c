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

/* by the device of the driver, or by that of its DRM device (drm0) below it */
struct linux_card *
linux_card_of(struct device *dev)
{
	struct linux_card *c;

	for (c = cards; c != NULL && c->dev != dev && c->dev != dev->dv_parent;
	    c = c->next)
		;
	if (c == NULL)
		panic("%s: not a card of this driver", dev->dv_xname);
	return (c);
}

struct drm_device *
freetnu_card_drm(struct device *dev)
{
	return (linux_card_of(dev)->drm);
}

struct pci_attach_args *
freetnu_card_pa(struct device *dev)
{
	return (linux_card_of(dev)->pa);
}

bool
freetnu_card_primary(struct device *dev)
{
	return (linux_card_primary(linux_card_of(dev)->pa));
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

struct irq_arg {
	irqreturn_t	(*handler)(int, void *);
	void		*arg;
};

static int
card_irq(void *v)
{
	struct irq_arg *a = v;

	return (a->handler(0, a->arg) != IRQ_NONE);
}

/* request_irq(), for a driver that asks late */
int
freetnu_card_irq(struct device *dev, irqreturn_t (*handler)(int, void *),
    void *arg, bool msi)
{
	struct linux_card *c = linux_card_of(dev);
	struct irq_arg *a = malloc(sizeof(*a), M_DEVBUF, M_WAITOK | M_ZERO);

	a->handler = handler;
	a->arg = arg;
	if (!msi)
		c->pa->pa_flags &= ~PCI_FLAGS_MSI_ENABLED;
	return (linux_card_interrupt(c, card_irq, a));
}

int
freetnu_has_msi(struct pci_dev *pdev)
{
	return ((freetnu_card_pa(pdev->_dev)->pa_flags &
	    PCI_FLAGS_MSI_ENABLED) != 0 &&
	    pci_get_capability(pdev->pc, pdev->tag, PCI_CAP_MSI, NULL,
	    NULL) ? 0 : -ENODEV);
}

int
pci_find_capability(struct pci_dev *pdev, int cap)
{
	int at;

	return (pci_get_capability(pdev->pc, pdev->tag, cap, &at, NULL) ?
	    at : 0);
}

unsigned long
freetnu_resource_flags(struct pci_dev *pdev, int bar)
{
	pcireg_t t = pci_mapreg_type(pdev->pc, pdev->tag,
	    PCI_MAPREG_START + 4 * bar);

	if (t == PCI_MAPREG_TYPE_IO)
		return (0x100);			/* IORESOURCE_IO */
	return (0x200 |				/* IORESOURCE_MEM */
	    (PCI_MAPREG_MEM_TYPE(t) == PCI_MAPREG_MEM_TYPE_64BIT ?
	    0x00100000 : 0));			/* IORESOURCE_MEM_64 */
}

/*
 * Registers and memory of a card. The kernel reaches them through its map of
 * all of physical memory: there is nothing to give back, and parts of what is
 * mapped already can be mapped again.
 */
static void *
io_map(phys_addr_t pa, size_t len, int flags)
{
	bus_space_handle_t h;

	if (len == 0 || _bus_space_map(cards->pa->pa_memt, pa, len,
	    BUS_SPACE_MAP_LINEAR | flags, &h) != 0)
		return (NULL);
	return (bus_space_vaddr(cards->pa->pa_memt, h));
}

void __iomem *
freetnu_ioremap(phys_addr_t pa, size_t len)
{
	return (io_map(pa, len, 0));
}

void
freetnu_iounmap(volatile void __iomem *va)
{
}

/* the ROM of the card, where the firmware left it an address */
int
pci_enable_rom(struct pci_dev *pdev)
{
	pcireg_t r = pci_conf_read(pdev->pc, pdev->tag, PCI_ROM_REG);

	if (PCI_ROM_ADDR(r) == 0)
		return (-ENODEV);
	pci_conf_write(pdev->pc, pdev->tag, PCI_ROM_REG, r | PCI_ROM_ENABLE);
	return (0);
}

void
pci_disable_rom(struct pci_dev *pdev)
{
	pci_conf_write(pdev->pc, pdev->tag, PCI_ROM_REG,
	    pci_conf_read(pdev->pc, pdev->tag, PCI_ROM_REG) & ~PCI_ROM_ENABLE);
}

void __iomem *
pci_map_rom(struct pci_dev *pdev, size_t *len)
{
	pcireg_t r = pci_conf_read(pdev->pc, pdev->tag, PCI_ROM_REG), m;

	pci_conf_write(pdev->pc, pdev->tag, PCI_ROM_REG, ~PCI_ROM_ENABLE);
	m = pci_conf_read(pdev->pc, pdev->tag, PCI_ROM_REG);
	pci_conf_write(pdev->pc, pdev->tag, PCI_ROM_REG, r);
	*len = PCI_ROM_SIZE(m);
	return (freetnu_ioremap(PCI_ROM_ADDR(r), *len));
}

void
pci_unmap_rom(struct pci_dev *pdev, void __iomem *va)
{
	freetnu_iounmap(va);
}

/* another function of the machine: only its registers are for asking */
struct pci_dev *
pci_get_domain_bus_and_slot(int domain, unsigned int bus, unsigned int devfn)
{
	struct pci_dev *p = kzalloc(sizeof(*p), GFP_KERNEL);
	pcireg_t id;

	p->pc = cards->pa->pa_pc;
	p->tag = pci_make_tag(p->pc, bus, PCI_SLOT(devfn), PCI_FUNC(devfn));
	id = pci_conf_read(p->pc, p->tag, PCI_ID_REG);
	if (PCI_VENDOR(id) == PCI_VENDOR_INVALID) {
		kfree(p);
		return (NULL);
	}
	p->devfn = devfn;
	p->vendor = PCI_VENDOR(id);
	p->device = PCI_PRODUCT(id);
	return (p);
}

void __iomem *
freetnu_ioremap_wc(phys_addr_t pa, size_t len)
{
	return (io_map(pa, len, BUS_SPACE_MAP_PREFETCHABLE));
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
