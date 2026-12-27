/*
 * PCI cards: a driver of Linux is offered them by OpenBSD's autoconf.
 */
#include "../include/lx.h"
#include <sys/device.h>
#include <linux/pci.h>
#include <linux/acpi.h>
#include <freetnu.h>
#include "core.h"

#define LX_CARDS	4
static struct pci_dev *cards[LX_CARDS];

static int
id_fits(const struct pci_device_id *i, const struct pci_attach_args *pa)
{
	pcireg_t sub = pci_conf_read(pa->pa_pc, pa->pa_tag, PCI_SUBSYS_ID_REG);

	return ((i->vendor == PCI_ANY_ID || i->vendor == PCI_VENDOR(pa->pa_id)) &&
	    (i->device == PCI_ANY_ID || i->device == PCI_PRODUCT(pa->pa_id)) &&
	    (i->subvendor == PCI_ANY_ID || i->subvendor == PCI_VENDOR(sub)) &&
	    (i->subdevice == PCI_ANY_ID || i->subdevice == PCI_PRODUCT(sub)) &&
	    ((i->class ^ (pa->pa_class >> 8)) & i->class_mask) == 0);
}

static struct pci_driver *
driver_for(const struct pci_attach_args *pa, const struct pci_device_id **id)
{
	struct pci_driver **d;
	const struct pci_device_id *i;

	for (d = lx_pci_drivers; *d != NULL; d++)
		for (i = (*d)->id_table; i->vendor != 0 || i->device != 0 || i->class_mask != 0; i++)
			if (id_fits(i, pa)) {
				*id = i;
				return (*d);
			}
	return (NULL);
}

static int
lxp_match(struct device *parent, void *match, void *aux)
{
	const struct pci_device_id *id;

	/* (a driver written for this kernel goes before) */
	return (driver_for(aux, &id) != NULL ? 1 : 0);
}

static void
describe(struct pci_dev *p, pcitag_t tag)
{
	pci_chipset_tag_t pc = p->pa.pa_pc;
	pcireg_t id = pci_conf_read(pc, tag, PCI_ID_REG), sub = pci_conf_read(pc, tag, PCI_SUBSYS_ID_REG);
	pcireg_t class = pci_conf_read(pc, tag, PCI_CLASS_REG);
	int bus, dev, func;

	pci_decompose_tag(pc, tag, &bus, &dev, &func);
	p->bus = &p->_bus;
	p->_bus.number = bus;
	p->devfn = PCI_DEVFN(dev, func);
	p->vendor = PCI_VENDOR(id);
	p->device = PCI_PRODUCT(id);
	p->subsystem_vendor = PCI_VENDOR(sub);
	p->subsystem_device = PCI_PRODUCT(sub);
	p->revision = PCI_REVISION(class);
	p->class = class >> 8;
}

/* (what pcim_iomap() has mapped goes with the driver) */
static void
bars_off(struct pci_dev *p)
{
	int b;

	for (b = 0; b < 6; b++)
		pci_iounmap(p, p->bar[b].va);
}

static void
lxp_attach(struct device *parent, struct device *self, void *aux)
{
	struct pci_dev *p = (struct pci_dev *)self;
	struct pci_attach_args *pa = aux;
	int b, i, off, error;
	pcireg_t type;

	p->driver = driver_for(pa, &p->id);
	p->pa = *pa;
	describe(p, pa->pa_tag);
	printf(": %s, revision %u\n", p->driver->name, p->revision);
	if (pa->pa_bridgetag != NULL && (p->bridge = kzalloc(sizeof(*p), GFP_KERNEL)) != NULL) {
		p->bridge->pa = *pa;
		p->bridge->pa.pa_tag = *pa->pa_bridgetag;
		describe(p->bridge, *pa->pa_bridgetag);
		p->_bus.self = p->bridge;
	}
	for (b = 0; b < 6; b++) {
		if (!pci_mapreg_probe(pa->pa_pc, pa->pa_tag, PCI_MAPREG_START + b * 4, &type))
			continue;
		pci_mapreg_info(pa->pa_pc, pa->pa_tag, PCI_MAPREG_START + b * 4, type, &p->bar[b].base, &p->bar[b].size, NULL);
		if (type == (PCI_MAPREG_TYPE_MEM | PCI_MAPREG_MEM_TYPE_64BIT))
			b++;
	}
	p->irq = lx_irq_number();
	for (i = 0; i < LX_CARDS && cards[i] != NULL; i++)
		;
	if (p->irq == 0 || i == LX_CARDS) {
		printf("%s: too many cards\n", self->dv_xname);
		return;
	}
	cards[i] = p;
	if (pci_get_capability(pa->pa_pc, pa->pa_tag, PCI_CAP_PWRMGMT, &off, NULL))
		pci_set_powerstate(pa->pa_pc, pa->pa_tag, PCI_PMCSR_STATE_D0);
	error = p->driver->probe(p, p->id);
	if (error != 0) {
		printf("%s: the driver could not start it (error %d)\n", self->dv_xname, error);
		lx_devm_release(self);
		bars_off(p);
		pci_disable_msix(p);
		lx_irq_done(p->irq);
		cards[i] = NULL;
		p->driver = NULL;
	}
}

static int
lxp_detach(struct device *self, int flags)
{
	struct pci_dev *p = (struct pci_dev *)self;
	int i;

	if (p->driver == NULL)
		return (0);
	p->driver->remove(p);
	lx_devm_release(self);
	bars_off(p);
	pci_disable_msix(p);
	lx_irq_done(p->irq);
	for (i = 0; i < LX_CARDS; i++)
		if (cards[i] == p)
			cards[i] = NULL;
	kfree(p->bridge);
	return (0);
}

static int old_suspend(struct device *d) { return (to_pci_dev(d)->driver->suspend(to_pci_dev(d), PMSG_SUSPEND)); }
static int old_resume(struct device *d) { return (to_pci_dev(d)->driver->resume(to_pci_dev(d))); }

/* Going to sleep and coming back: as if the card had been taken out. */
static int
lxp_activate(struct device *self, int act)
{
	static const struct dev_pm_ops old = { .suspend = old_suspend, .resume = old_resume };
	struct pci_driver *d = ((struct pci_dev *)self)->driver;

	if (d == NULL)
		return (0);
	if (act == DVACT_QUIESCE || act == DVACT_WAKEUP)
		return (lx_net_power(self, d->suspend != NULL && d->resume != NULL ? &old : d->driver.pm, act == DVACT_WAKEUP));
	return (0);
}

static const struct cfattach lxp_ca = { sizeof(struct pci_dev), lxp_match, lxp_attach, lxp_detach, lxp_activate };
static struct cfdriver lxp_cd = { NULL, NULL, DV_IFNET };
static char lxp_name[16];

int
lx_pci_register(struct pci_driver *d)
{
	int i;

	for (i = 0; lx_pci_drivers[i] != NULL; i++)
		if (lx_pci_drivers[i] == d)
			return (0);
	if (i + 1 >= lx_pci_room)
		return (-ENOSPC);
	lx_pci_drivers[i] = d;
	return (0);
}

int
lx_pci_start(void)
{
	static long loc[] = { -1, -1 };
	static short no_parents[] = { -1 };
	static struct freetnu_cfimage im;

	if (lx_pci_drivers[0] == NULL)
		return (0);
	snprintf(lxp_name, sizeof(lxp_name), "%s-", lx_family);
	lxp_cd.cd_name = lxp_name;
	im.cf.cf_attach = &lxp_ca;
	im.cf.cf_driver = &lxp_cd;
	im.cf.cf_fstate = FSTATE_STAR;
	im.cf.cf_loc = loc;
	im.cf.cf_parents = no_parents;
	im.parent = "pci";
	freetnu_config_image(&im);
	return (freetnu_pci_probe_class(PCI_CLASS_NETWORK));
}

/*
 * A driver that has lost its card (Linux: device_reprobe(), or removing it
 * and looking for new ones) gets it once more from the beginning. Called
 * from a work of the driver, which must not be waited for by its remove().
 */
int lx_starts_anew;

int
lx_pci_again(struct device *d)
{
	int i, e;

	for (i = 0; i < LX_CARDS && (cards[i] == NULL || &cards[i]->dev != d); i++)
		;
	if (i == LX_CARDS)
		return (-ENODEV);
	lx_starts_anew = 1;
	e = config_detach(d, DETACH_FORCE);
	lx_starts_anew = 0;
	if (e != 0)
		return (-EBUSY);
	/* (`d' is gone: nothing may be said about it by who called) */
	if (freetnu_pci_probe_class(PCI_CLASS_NETWORK) <= 0) {
		printf("%s: the card does not come back\n", lx_family);
		lxn_park_end();
	}
	return (0);
}

/* ---- what drivers ask of the bus ---- */

#define PC(p)	((p)->pa.pa_pc)
#define TAG(p)	((p)->pa.pa_tag)

int pci_read_config_dword(struct pci_dev *p, int r, u32 *v) { *v = pci_conf_read(PC(p), TAG(p), r & ~3); return (0); }
int pci_read_config_word(struct pci_dev *p, int r, u16 *v) { *v = pci_conf_read(PC(p), TAG(p), r & ~3) >> ((r & 2) * 8); return (0); }
int pci_read_config_byte(struct pci_dev *p, int r, u8 *v) { *v = pci_conf_read(PC(p), TAG(p), r & ~3) >> ((r & 3) * 8); return (0); }
int pci_write_config_dword(struct pci_dev *p, int r, u32 v) { pci_conf_write(PC(p), TAG(p), r, v); return (0); }

/* Configuration space is written 32 bits at a time. */
static void
part(struct pci_dev *p, int r, u32 mask, u32 v)
{
	int s = (r & 3) * 8, cap = 0;
	u32 old = pci_conf_read(PC(p), TAG(p), r & ~3);

	/* the other half of these is a status, whose bits go when written as ones */
	pci_get_capability(PC(p), TAG(p), PCI_CAP_PCIEXPRESS, &cap, NULL);
	if ((r & ~3) == PCI_COMMAND_STATUS_REG || (cap != 0 && (r & ~3) >= cap && (r & ~3) < cap + 0x3c))
		old &= 0x0000ffff;
	pci_conf_write(PC(p), TAG(p), r & ~3, (old & ~(mask << s)) | (v & mask) << s);
}
int pci_write_config_word(struct pci_dev *p, int r, u16 v) { part(p, r, 0xffff, v); return (0); }
int pci_write_config_byte(struct pci_dev *p, int r, u8 v) { part(p, r, 0xff, v); return (0); }

int
pci_find_capability(struct pci_dev *p, int c)
{
	int off;

	return (pci_get_capability(PC(p), TAG(p), c, &off, NULL) ? off : 0);
}

int
pci_find_ext_capability(struct pci_dev *p, int c)
{
	int off;

	return (pci_get_ext_capability(PC(p), TAG(p), c, &off, NULL) ? off : 0);
}

int
pcie_capability_read_word(struct pci_dev *p, int r, u16 *v)
{
	int cap = pci_find_capability(p, PCI_CAP_PCIEXPRESS);

	*v = 0;
	return (cap == 0 ? -EINVAL : pci_read_config_word(p, cap + r, v));
}

int
pcie_capability_read_dword(struct pci_dev *p, int r, u32 *v)
{
	int cap = pci_find_capability(p, PCI_CAP_PCIEXPRESS);

	*v = 0;
	return (cap == 0 ? -EINVAL : pci_read_config_dword(p, cap + r, v));
}

int
pcie_capability_write_word(struct pci_dev *p, int r, u16 v)
{
	int cap = pci_find_capability(p, PCI_CAP_PCIEXPRESS);

	return (cap == 0 ? -EINVAL : pci_write_config_word(p, cap + r, v));
}

int
pcie_capability_clear_and_set_word(struct pci_dev *p, int r, u16 clear, u16 set)
{
	u16 v;

	if (pcie_capability_read_word(p, r, &v) != 0)
		return (-EINVAL);
	return (pcie_capability_write_word(p, r, (v & ~clear) | set));
}

int
pci_enable_device(struct pci_dev *p)
{
	pcireg_t c = pci_conf_read(PC(p), TAG(p), PCI_COMMAND_STATUS_REG) & 0xffff;

	pci_set_powerstate(PC(p), TAG(p), PCI_PMCSR_STATE_D0);
	pci_conf_write(PC(p), TAG(p), PCI_COMMAND_STATUS_REG, c | PCI_COMMAND_MEM_ENABLE | PCI_COMMAND_IO_ENABLE);
	return (0);
}

static void
master(struct pci_dev *p, int on)
{
	pcireg_t c = pci_conf_read(PC(p), TAG(p), PCI_COMMAND_STATUS_REG) & 0xffff;

	pci_conf_write(PC(p), TAG(p), PCI_COMMAND_STATUS_REG, on ? c | PCI_COMMAND_MASTER_ENABLE : c & ~PCI_COMMAND_MASTER_ENABLE);
}
void pci_set_master(struct pci_dev *p) { master(p, 1); }
void pci_clear_master(struct pci_dev *p) { master(p, 0); }
void pci_disable_device(struct pci_dev *p) { master(p, 0); }

int
pci_set_power_state(struct pci_dev *p, pci_power_t s)
{
	pci_set_powerstate(PC(p), TAG(p), s);
	return (0);
}

unsigned long pci_resource_len(struct pci_dev *p, int b) { return (p->bar[b].size); }
struct pci_dev *pci_upstream_bridge(struct pci_dev *p) { return (p->bridge); }

void __iomem *
pci_iomap(struct pci_dev *p, int b, unsigned long max)
{
	int r = PCI_MAPREG_START + b * 4;

	if (b < 0 || b >= 6)
		return (NULL);
	if (p->bar[b].va != NULL)
		return (p->bar[b].va);
	if (pci_mapreg_map(&p->pa, r, pci_mapreg_type(PC(p), TAG(p), r), BUS_SPACE_MAP_LINEAR, &p->bar[b].t, &p->bar[b].h, &p->bar[b].base, &p->bar[b].size, 0) != 0) {
		printf("%s: its registers cannot be mapped\n", pci_name(p));
		return (NULL);
	}
	p->bar[b].va = bus_space_vaddr(p->bar[b].t, p->bar[b].h);
	return (p->bar[b].va);
}

void
pci_iounmap(struct pci_dev *p, void __iomem *va)
{
	int b;

	for (b = 0; b < 6; b++)
		if (va != NULL && p->bar[b].va == va) {
			bus_space_unmap(p->bar[b].t, p->bar[b].h, p->bar[b].size);
			p->bar[b].va = NULL;
		}
}

int
lx_pcim_iomap(struct pci_dev *p, int mask)
{
	int b;

	for (b = 0; b < 6; b++)
		if ((mask & (1 << b)) && pci_iomap(p, b, 0) == NULL)
			return (-ENOMEM);
	return (0);
}

void __iomem * const *
pcim_iomap_table(struct pci_dev *p)
{
	static void __iomem *t[6];
	int b;

	for (b = 0; b < 6; b++)
		t[b] = p->bar[b].va;
	return (t);
}

int
pci_alloc_irq_vectors(struct pci_dev *p, unsigned int least, unsigned int most, unsigned int kinds)
{
	pci_intr_handle_t ih;

	if (least > 1)
		return (-ENOSPC);
	p->msi_enabled = 0;
	if ((kinds & PCI_IRQ_MSI) && !freetnu_option("wlannomsi") && pci_intr_map_msi(&p->pa, &ih) == 0)
		p->msi_enabled = 1;
	else if (!(kinds & PCI_IRQ_INTX) || pci_intr_map(&p->pa, &ih) != 0)
		return (-ENOSPC);
	return (1);
}

void
pci_free_irq_vectors(struct pci_dev *p)
{
	p->msi_enabled = 0;
}

/* As many as there are, at least `least': each has a number of its own. */
int
pci_enable_msix_range(struct pci_dev *p, struct msix_entry *e, int least, int most)
{
	pci_intr_handle_t ih;
	int n, irq;

	if (freetnu_option("wlannomsi") || p->msix_enabled != 0 || p->msi_enabled)
		return (-EINVAL);
	for (n = 0; n < min(most, LX_VECTORS) && pci_intr_map_msix(&p->pa, e[n].entry, &ih) == 0; n++) {
		if ((irq = lx_irq_number()) == 0)
			break;
		p->vec[n].irq = e[n].vector = irq;
		p->vec[n].entry = e[n].entry;
	}
	p->msix_enabled = n;
	if (n < least || n == 0) {
		pci_disable_msix(p);
		return (-ENOSPC);
	}
	return (n);
}

void
pci_disable_msix(struct pci_dev *p)
{
	int i;

	for (i = 0; i < p->msix_enabled; i++)
		lx_irq_done(p->vec[i].irq);
	p->msix_enabled = 0;
}

struct irq_of { struct pci_dev *p; void *ih; };

/* The card of an interrupt, and its MSI-X entry or -1. */
static struct pci_dev *
card_of(unsigned int irq, int *entry)
{
	int i, n;

	*entry = -1;
	for (i = 0; i < LX_CARDS; i++) {
		if (cards[i] == NULL)
			continue;
		if (cards[i]->irq == irq)
			return (cards[i]);
		for (n = 0; n < cards[i]->msix_enabled; n++)
			if (cards[i]->vec[n].irq == irq) {
				*entry = cards[i]->vec[n].entry;
				return (cards[i]);
			}
	}
	return (NULL);
}

void *
lx_pci_irq(unsigned int irq, int (*f)(void *), void *arg)
{
	pci_intr_handle_t ih;
	struct irq_of *o;
	int entry, bad;
	struct pci_dev *p = card_of(irq, &entry);

	if (p == NULL || (o = kzalloc(sizeof(*o), GFP_KERNEL)) == NULL)
		return (NULL);
	o->p = p;
	bad = entry >= 0 ? pci_intr_map_msix(&p->pa, entry, &ih) : p->msi_enabled ? pci_intr_map_msi(&p->pa, &ih) : pci_intr_map(&p->pa, &ih);
	if (bad || (o->ih = pci_intr_establish(PC(p), ih, IPL_NET, f, arg, pci_name(p))) == NULL) {
		printf("%s: no interrupt\n", pci_name(p));
		kfree(o);
		return (NULL);
	}
	if (entry <= 0)
		printf("%s: %s\n", pci_name(p), pci_intr_string(PC(p), ih));
	return (o);
}

void
lx_pci_irq_off(void *c)
{
	struct irq_of *o = c;

	pci_intr_disestablish(PC(o->p), o->ih);
	kfree(o);
}

/*
 * A reset of this function of the card and of no other. What the bus and we
 * have written into its configuration is put back afterwards.
 */
int
pci_reset_function(struct pci_dev *p)
{
	static const int regs[] = { 0x3c, 0x30, 0x24, 0x20, 0x1c, 0x18, 0x14, 0x10, 0x0c };
	int pcie = pci_find_capability(p, PCI_CAP_PCIEXPRESS), msi = pci_find_capability(p, PCI_CAP_MSI), msix = pci_find_capability(p, PCI_CAP_MSIX), i;
	u32 was[nitems(regs)], cmd, dev, link, dev2, m[4], x, v;

	if (pcie == 0 || pcie_capability_read_dword(p, PCI_EXP_DEVCAP, &v) != 0 || !(v & PCI_EXP_DEVCAP_FLR))
		return (-ENOTTY);
	pci_read_config_dword(p, PCI_COMMAND_STATUS_REG, &cmd);
	pci_write_config_dword(p, PCI_COMMAND_STATUS_REG, (cmd & 0xffff & ~(PCI_COMMAND_MASTER_ENABLE | PCI_COMMAND_MEM_ENABLE)) | PCI_COMMAND_INTERRUPT_DISABLE);
	for (i = 0; i < nitems(regs); i++)
		pci_read_config_dword(p, regs[i], &was[i]);
	pci_read_config_dword(p, pcie + PCI_EXP_DEVCTL, &dev);
	pci_read_config_dword(p, pcie + PCI_EXP_LNKCTL, &link);
	pci_read_config_dword(p, pcie + PCI_EXP_DEVCTL2, &dev2);
	for (i = 0; msi != 0 && i < 4; i++)
		pci_read_config_dword(p, msi + i * 4, &m[i]);
	if (msix != 0)
		pci_read_config_dword(p, msix, &x);
	/* what it has asked of the memory comes first */
	for (i = 0, v = dev; i < 100 && (v & PCI_EXP_DEVSTA_TRPND << 16); i++) {
		lx_usleep(1000);
		pci_read_config_dword(p, pcie + PCI_EXP_DEVCTL, &v);
	}
	pci_write_config_dword(p, pcie + PCI_EXP_DEVCTL, (dev & 0xffff) | PCI_EXP_DEVCTL_BCR_FLR);
	for (i = 0; i < 20; i++) {
		lx_usleep(100000);
		pci_read_config_dword(p, PCI_ID_REG, &v);
		if (v != 0xffffffff && (v & 0xffff) != 0x0001)
			break;
	}
	if (i == 20) {
		printf("%s: it does not come back from a reset\n", pci_name(p));
		return (-ENODEV);
	}
	pci_write_config_dword(p, pcie + PCI_EXP_DEVCTL, dev & 0xffff);
	pci_write_config_dword(p, pcie + PCI_EXP_LNKCTL, link & 0xffff);
	pci_write_config_dword(p, pcie + PCI_EXP_DEVCTL2, dev2 & 0xffff);
	for (i = 0; i < nitems(regs); i++)
		pci_write_config_dword(p, regs[i], was[i]);
	for (i = 3; msi != 0 && i >= 0; i--)
		pci_write_config_dword(p, msi + i * 4, m[i]);
	if (msix != 0)
		pci_write_config_dword(p, msix, x);
	pci_write_config_dword(p, PCI_COMMAND_STATUS_REG, cmd & 0xffff);
	return (0);
}

void
pcie_aspm_off(struct pci_dev *p)
{
	pcie_capability_clear_and_set_word(p, PCI_EXP_LNKCTL, PCI_EXP_LNKCTL_ASPMC, 0);
	if (p->bridge != NULL)
		pcie_capability_clear_and_set_word(p->bridge, PCI_EXP_LNKCTL, PCI_EXP_LNKCTL_ASPMC, 0);
}
