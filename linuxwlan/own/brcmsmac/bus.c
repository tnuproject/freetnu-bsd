/*
 * Copyright (c) 2010 Broadcom Corporation
 *
 * Permission to use, copy, modify, and/or distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 *
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
 * WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR ANY
 * SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
 * WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN ACTION
 * OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF OR IN
 * CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 */
/*
 * The bus inside Broadcom's wireless cards (BCM4313, 43224, 43225): which
 * cores there are, how one is reset, and the power management unit. After
 * aiutils.c and pmu.c, which brcmsmac had of its own in Linux 3.2; the
 * functions have the names that it calls today.
 *
 * The first register window of these cards (16 KB) shows four things at once:
 * a core and its wrapper, wherever two registers of the configuration space
 * point, then the PCIe core, then ChipCommon. The driver needs just one core
 * beside those two, the radio's, so the window is moved once and stays.
 */
#include "../../include/lx.h"
#include <linux/pci.h>
#include <chipcommon.h>
#include <soc.h>
#include "bus.h"

#define CORE_SIZE		0x1000
#define ENUM_BASE		0x18000000	/* ChipCommon is always here */

/* configuration space */
#define PCI_BAR0_WIN		0x80
#define PCI_BAR0_WIN2		0xac
#define PCI_INT_MASK		0x94
#define PCI_SBIM_SHIFT		8		/* a bit for each core */

/* the window */
#define WIN_CORE		0x0000
#define WIN_WRAP		0x1000
#define WIN_PCIE		0x2000
#define WIN_CC			0x3000

/* the list of cores, words of 32 bits */
#define ER_REMAPCONTROL		0xe00		/* here the list has ended */
#define ER_VALID		0x1
#define ER_TAG			0xe
#define ER_TAG1			0x6
#define ER_CI			0x0
#define ER_MP			0x2
#define ER_ADD			0x4
#define ER_END			0xe
#define CIA_MFG(a)		((a) >> 20)
#define CIA_CID(a)		(((a) >> 8) & 0xfff)
#define CIA_CCL(a)		(((a) >> 4) & 0xf)
#define CIB_REV(b)		((b) >> 24)
#define CIB_NSW(b)		(((b) >> 19) & 0x1f)
#define CIB_NMW(b)		(((b) >> 14) & 0x1f)
#define CIB_NSP(b)		(((b) >> 9) & 0x1f)
#define CIB_NMP(b)		(((b) >> 4) & 0x1f)
#define AD_ADDR			0xfffff000
#define AD_PORT(d)		(((d) >> 8) & 0xf)
#define AD_KIND			0xc0
#define AD_SLAVE		0x00
#define AD_BRIDGE		0x40
#define AD_SWRAP		0x80
#define AD_MWRAP		0xc0
#define AD_SIZE(d)		(((d) >> 4) & 3)	/* 3: in the next word */
#define AD_64			0x8

#define RESET			1		/* BCMA_RESET_CTL */
#define IOCTL_CLOCK		0x1
#define IOCTL_FORCE		0x2		/* gated clocks run too */

#define PCTL_NOILP_ON_WAIT	0x00000200
#define CLK_FORCEHT		0x00000002	/* clk_ctl_st */
#define CLK_HTAVAIL		0x00020000

/* ---- ChipCommon and the power management unit ---- */

u32
bcma_chipco_gpio_control(struct bcma_drv_cc *cc, u32 mask, u32 val)
{
	u32 v = (bcma_cc_read32(cc, CC(gpiocontrol)) & ~mask) | (val & mask);

	bcma_cc_write32(cc, CC(gpiocontrol), v);
	return (v);
}

/* The crystal of all three chips. */
u32 bcma_chipco_get_alp_clock(struct bcma_drv_cc *cc) { return (20000000); }

/* Registers behind an address and a data register. */
static void
indirect(struct bcma_drv_cc *cc, u32 at, u32 data, u32 r, u32 keep, u32 set)
{
	bcma_cc_write32(cc, at, r);
	(void)bcma_cc_read32(cc, at);
	bcma_cc_write32(cc, data, keep == 0 ? set : (bcma_cc_read32(cc, data) & keep) | set);
	(void)bcma_cc_read32(cc, data);
}
void bcma_chipco_pll_write(struct bcma_drv_cc *cc, u32 r, u32 v) { indirect(cc, CC(pllcontrol_addr), CC(pllcontrol_data), r, 0, v); }
void bcma_chipco_pll_maskset(struct bcma_drv_cc *cc, u32 r, u32 keep, u32 set) { indirect(cc, CC(pllcontrol_addr), CC(pllcontrol_data), r, keep, set); }
void bcma_chipco_chipctl_maskset(struct bcma_drv_cc *cc, u32 r, u32 keep, u32 set) { indirect(cc, CC(chipcontrol_addr), CC(chipcontrol_data), r, keep, set); }
void bcma_chipco_regctl_maskset(struct bcma_drv_cc *cc, u32 r, u32 keep, u32 set) { indirect(cc, CC(regcontrol_addr), CC(regcontrol_data), r, keep, set); }

/* The clock of the 43224 and 43225 a little beside its place, where a harmonic of it would be heard on the channel. */
void
bcma_pmu_spuravoid_pllupdate(struct bcma_drv_cc *cc, int beside)
{
	static const u32 pll[2][6] = {
		{ 0x11100010, 0x000c0c06, 0x03000a08, 0x00000000, 0x200005c0, 0x88888815 },
		{ 0x11500010, 0x000c0c06, 0x0f600a08, 0x00000000, 0x2001e920, 0x88888815 },
	};
	u16 id = cc->core->bus->chipinfo.id;
	int i;

	if (id != BCMA_CHIP_ID_BCM43224 && id != BCMA_CHIP_ID_BCM43225)
		return;
	for (i = 0; i < 6; i++)
		bcma_chipco_pll_write(cc, i, pll[beside == 1][i]);
	bcma_cc_set32(cc, BCMA_CC_PMU_CTL, BCMA_CC_PMU_CTL_PLL_UPD);
}

static void
power_init(struct bcma_bus *b)
{
	struct bcma_drv_cc *cc = &b->drv_cc;
	u32 rev = bcma_cc_read32(cc, CC(pmucapabilities)) & PCAP_REV_MASK;

	if (rev == 1)
		bcma_cc_mask32(cc, BCMA_CC_PMU_CTL, ~PCTL_NOILP_ON_WAIT);
	else if (rev >= 2)
		bcma_cc_set32(cc, BCMA_CC_PMU_CTL, PCTL_NOILP_ON_WAIT);

	if (b->chipinfo.id == BCMA_CHIP_ID_BCM4313) {
		/* what may be switched on, then what stays on: base band, crystal and its clock, the PLL's supply */
		bcma_cc_write32(cc, CC(max_res_mask), 0xffff);
		bcma_cc_write32(cc, CC(min_res_mask), 0x200d);
	}
	mdelay(2);

	/* the lamps' pins drive 12 mA */
	if (b->chipinfo.id == BCMA_CHIP_ID_BCM4313)
		bcma_chipco_chipctl_maskset(cc, 0, ~0x7, 0x7);
	else if (b->chipinfo.id == BCMA_CHIP_ID_BCM43224 && b->chipinfo.rev == 0) {
		bcma_cc_set32(cc, BCMA_CC_CHIPCTL, 0x8000);
		bcma_chipco_chipctl_maskset(cc, 0, ~0x00f000f0, 0x00f000f0);
	} else if (b->chipinfo.id == BCMA_CHIP_ID_BCM43224)
		bcma_chipco_chipctl_maskset(cc, 0, ~0xf0, 0xf0);
}

/* ---- a core ---- */

bool
bcma_core_is_enabled(struct bcma_device *c)
{
	return ((bcma_aread32(c, BCMA_IOCTL) & (IOCTL_CLOCK | IOCTL_FORCE)) == IOCTL_CLOCK &&
	    (bcma_aread32(c, BCMA_RESET_CTL) & RESET) == 0);
}

void
bcma_core_disable(struct bcma_device *c, u32 flags)
{
	if (bcma_aread32(c, BCMA_RESET_CTL) & RESET)
		return;
	bcma_awrite32(c, BCMA_IOCTL, flags);
	(void)bcma_aread32(c, BCMA_IOCTL);
	udelay(10);
	bcma_awrite32(c, BCMA_RESET_CTL, RESET);
	(void)bcma_aread32(c, BCMA_RESET_CTL);
	udelay(1);
}

/* Reset it, whatever it was doing, and let it run. */
int
bcma_core_enable(struct bcma_device *c, u32 flags)
{
	bcma_core_disable(c, flags);
	bcma_awrite32(c, BCMA_IOCTL, flags | IOCTL_CLOCK | IOCTL_FORCE);
	(void)bcma_aread32(c, BCMA_IOCTL);
	bcma_awrite32(c, BCMA_RESET_CTL, 0);
	(void)bcma_aread32(c, BCMA_RESET_CTL);
	udelay(1);
	bcma_awrite32(c, BCMA_IOCTL, flags | IOCTL_CLOCK);
	(void)bcma_aread32(c, BCMA_IOCTL);
	udelay(1);
	return (0);
}

/* (the driver sets the radio core's own request; this is for chips without a PMU, and none of ours is) */
void
bcma_core_set_clockmode(struct bcma_device *c, enum bcma_clkmode m)
{
	int i;

	if (m != BCMA_CLKMODE_FAST) {
		bcma_mask32(c, CC(clk_ctl_st), ~CLK_FORCEHT);
		return;
	}
	bcma_set32(c, CC(clk_ctl_st), CLK_FORCEHT);
	for (i = 0; i < 1500 && !(bcma_read32(c, CC(clk_ctl_st)) & CLK_HTAVAIL); i++)
		udelay(10);
}

/* ---- which cores there are ---- */

struct list {
	struct bcma_bus	*b;
	u32		 at;	/* the next word */
};

static u32
word(struct list *l)
{
	u32 w = l->at < ER_REMAPCONTROL ? readl(l->b->mmio + WIN_CORE + l->at) : ER_END | ER_VALID;

	l->at += 4;
	return (w);
}

/* The next valid word, or the next with this tag. */
static u32
next(struct list *l, u32 mask, u32 tag)
{
	u32 w;

	do
		w = word(l);
	while (w != (ER_END | ER_VALID) && ((w & ER_VALID) == 0 || (w & mask) != tag));
	return (w);
}

/* The next address, if it is one of this kind on this port: 1, and where it is and how much. */
static int
address(struct list *l, u32 port, u32 kind, u32 *addr, u32 *size)
{
	u32 was = l->at, w = next(l, 0, 0), s;

	if ((w & ER_TAG1) != ER_ADD || w == (ER_END | ER_VALID) || AD_PORT(w) != port || (w & AD_KIND) != kind) {
		l->at = was;
		return (0);
	}
	*addr = w & AD_ADDR;
	if (w & AD_64)
		(void)word(l);
	if (AD_SIZE(w) != 3)
		*size = CORE_SIZE << AD_SIZE(w);
	else {
		s = word(l);
		*size = s & AD_ADDR;
		if (s & AD_64)
			(void)word(l);
	}
	return (1);
}

static int
scan(struct bcma_bus *b)
{
	struct pci_dev *p = b->host_pci;
	struct list l = { b, 0 };
	u32 rom, id, a, c, addr, size, x;
	unsigned int i, bridge;

	pci_write_config_dword(p, PCI_BAR0_WIN, ENUM_BASE);
	id = readl(b->mmio + WIN_CORE + CC(chipid));
	b->chipinfo.id = id & CID_ID_MASK;
	b->chipinfo.rev = (id & CID_REV_MASK) >> CID_REV_SHIFT;
	b->chipinfo.pkg = (id & CID_PKG_MASK) >> CID_PKG_SHIFT;
	if (id == 0xffffffff || (id & CID_TYPE_MASK) >> CID_TYPE_SHIFT != 1) {
		dev_err(&p->dev, "a chip with another bus inside (%08x)\n", id);
		return (-ENODEV);
	}
	rom = readl(b->mmio + WIN_CORE + CC(eromptr));
	pci_write_config_dword(p, PCI_BAR0_WIN, rom);

	while ((a = next(&l, ER_TAG, ER_CI)) != (ER_END | ER_VALID)) {
		struct bcma_device *d = &b->cores[b->nr_cores];

		c = word(&l);
		if ((c & (ER_TAG | ER_VALID)) != (ER_CI | ER_VALID))
			goto bad;
		if ((CIA_MFG(a) == BCMA_MANUF_ARM && CIA_CID(a) == BCMA_CORE_DEFAULT) || CIB_NSP(c) == 0)
			continue;
		if (CIB_NMW(c) + CIB_NSW(c) == 0)
			continue;	/* not a core */
		if (b->nr_cores == BCMA_CORES)
			goto bad;
		for (i = 0; i < CIB_NMP(c); i++)
			if ((next(&l, 0, 0) & ER_TAG) != ER_MP)
				goto bad;
		bridge = 0;
		if (!address(&l, 0, AD_SLAVE, &d->addr, &size)) {
			if (!address(&l, 0, AD_BRIDGE, &d->addr, &size))
				goto bad;
			bridge = 1;
		}
		for (i = 0; i < CIB_NSP(c); i++)
			while (address(&l, i, AD_SLAVE, &addr, &size))
				;
		d->wrap = 0;
		for (i = 0; i < CIB_NMW(c); i++) {
			if (!address(&l, i, AD_MWRAP, &addr, &size) || size != CORE_SIZE)
				goto bad;
			if (i == 0)
				d->wrap = addr;
		}
		for (i = 0; i < CIB_NSW(c); i++) {
			if (!address(&l, (CIB_NSP(c) == 1 ? 0 : 1) + i, AD_SWRAP, &addr, &size) || size != CORE_SIZE)
				goto bad;
			if (i == 0 && CIB_NMW(c) == 0)
				d->wrap = addr;
		}
		if (bridge)
			continue;
		d->bus = b;
		d->id.manuf = CIA_MFG(a);
		d->id.id = CIA_CID(a);
		d->id.rev = CIB_REV(c);
		d->id.class = CIA_CCL(a);
		d->core_index = b->nr_cores++;
		d->dma_dev = &p->dev;
		d->irq = p->irq;
		strlcpy(d->dev.dv_xname, p->dev.dv_xname, sizeof(d->dev.dv_xname));
	}
	for (i = 0; i < b->nr_cores; i++) {
		struct bcma_device *d = &b->cores[i];

		x = d->id.manuf == BCMA_MANUF_BCM ? d->id.id : 0;
		if (x == BCMA_CORE_CHIPCOMMON && b->drv_cc.core == NULL) {
			b->drv_cc.core = d;
			d->io_addr = b->mmio + WIN_CC;
		} else if (x == BCMA_CORE_PCIE && b->pcie == NULL) {
			b->pcie = d;
			d->io_addr = b->mmio + WIN_PCIE;
		} else if (x == BCMA_CORE_80211 && b->wifi == NULL) {
			b->wifi = d;
			d->io_addr = b->mmio + WIN_CORE;
			d->io_wrap = b->mmio + WIN_WRAP;
		}
	}
	if (b->drv_cc.core == NULL || b->pcie == NULL || b->wifi == NULL || b->wifi->wrap == 0) {
		dev_err(&p->dev, "chip %x: of its %d cores one that is needed is missing\n", b->chipinfo.id, b->nr_cores);
		return (-ENODEV);
	}
	return (0);
bad:
	dev_err(&p->dev, "chip %x: the list of its cores cannot be read (at %x)\n", b->chipinfo.id, l.at);
	return (-ENODEV);
}

/* The window on the radio's core: after a reset, and after sleep, which forgets it. */
static void
point(struct bcma_bus *b)
{
	u32 v;

	pci_write_config_dword(b->host_pci, PCI_BAR0_WIN, b->wifi->addr);
	pci_write_config_dword(b->host_pci, PCI_BAR0_WIN2, b->wifi->wrap);
	/* register 0x41: retries of the PCI bus do not disturb the processor's sleep */
	pci_read_config_dword(b->host_pci, 0x40, &v);
	if (v & 0x0000ff00)
		pci_write_config_dword(b->host_pci, 0x40, v & 0xffff00ff);
}

/* The interrupts of a core reach the machine, or do not. */
int
bcma_host_pci_irq_ctl(struct bcma_bus *b, struct bcma_device *c, bool on)
{
	u32 v, bit = 1U << (c->core_index + PCI_SBIM_SHIFT);

	pci_read_config_dword(b->host_pci, PCI_INT_MASK, &v);
	pci_write_config_dword(b->host_pci, PCI_INT_MASK, on ? v | bit : v & ~bit);
	return (0);
}

/* ---- the card ---- */

static struct bcma_driver *driver;	/* brcmsmac: registered before the cards are looked for (core/main.c) */
int bcma_driver_register(struct bcma_driver *d) { driver = d; return (0); }
void bcma_driver_unregister(struct bcma_driver *d) { driver = NULL; }

static void
common(struct bcma_bus *b)
{
	struct bcma_drv_cc *cc = &b->drv_cc;

	bcma_cc_write32(cc, CC(gpiopullup), 0);
	bcma_cc_write32(cc, CC(gpiopulldown), 0);
	power_init(b);
	/* a lamp that dims: on for 10 of 100 */
	bcma_cc_write32(cc, CC(gpiotimerval), 10 << 16 | 90);
}

static int
card_probe(struct pci_dev *p, const struct pci_device_id *id)
{
	const struct bcma_device_id *i;
	struct bcma_bus *b;
	char name[8];
	int e;

	if (driver == NULL || (b = devm_kzalloc(&p->dev, sizeof(*b), GFP_KERNEL)) == NULL)
		return (-ENOMEM);
	pci_set_drvdata(p, b);
	b->hosttype = BCMA_HOSTTYPE_PCI;
	b->host_pci = p;
	b->boardinfo.vendor = p->subsystem_vendor;
	b->boardinfo.type = p->subsystem_device;
	pci_enable_device(p);
	pci_set_master(p);
	if ((b->mmio = pci_iomap(p, 0, 0)) == NULL)
		return (-ENOMEM);
	if (pci_resource_len(p, 0) < WIN_CC + CORE_SIZE) {
		dev_err(&p->dev, "its window is too small (%lu bytes)\n", pci_resource_len(p, 0));
		e = -ENODEV;
		goto out;
	}
	/* the wire, as Linux does with these; a message where there is none */
	if (pci_alloc_irq_vectors(p, 1, 1, PCI_IRQ_INTX) < 0 && pci_alloc_irq_vectors(p, 1, 1, PCI_IRQ_MSI) < 0) {
		dev_err(&p->dev, "no interrupt\n");
		e = -ENODEV;
		goto out;
	}
	if ((e = scan(b)) != 0)
		goto out;
	point(b);
	bcma_pcie_setup(b);
	if ((e = bcma_sprom_get(b)) != 0)
		goto out;
	common(b);
	bcma_pcie_attach(b);
	/* (Broadcom counts four digits in hexadecimal and five in decimal) */
	snprintf(name, sizeof(name), b->chipinfo.id > 0x9999 ? "%u" : "%x", b->chipinfo.id);
	dev_info(&p->dev, "BCM%s revision %u, core %u, board %04x:%04x revision %x\n", name,
	    b->chipinfo.rev, b->wifi->id.rev, b->boardinfo.vendor, b->boardinfo.type, b->sprom.board_rev);
	for (i = driver->id_table; i->manuf != 0; i++)
		if (i->manuf == b->wifi->id.manuf && i->id == b->wifi->id.id && i->rev == b->wifi->id.rev)
			break;
	e = i->manuf != 0 ? driver->probe(b->wifi) : -ENODEV;
	if (e == 0)
		return (0);
out:
	pci_free_irq_vectors(p);
	pci_iounmap(p, b->mmio);
	pci_disable_device(p);
	return (e);
}

static void
card_remove(struct pci_dev *p)
{
	struct bcma_bus *b = pci_get_drvdata(p);

	driver->remove(b->wifi);
	pci_free_irq_vectors(p);
	pci_iounmap(p, b->mmio);
	pci_disable_device(p);
}

static int
card_suspend(struct pci_dev *p, pm_message_t m)
{
	struct bcma_bus *b = pci_get_drvdata(p);
	int e = driver->suspend(b->wifi);

	return (e);
}

static int
card_resume(struct pci_dev *p)
{
	struct bcma_bus *b = pci_get_drvdata(p);

	pci_enable_device(p);
	pci_set_master(p);
	point(b);
	bcma_pcie_setup(b);
	common(b);
	bcma_pcie_attach(b);
	return (driver->resume(b->wifi));
}

/* What brcmsmac takes (brcms_c_chipmatch_pci) of what exists as a PCI card. */
static const struct pci_device_id brcmsmac_cards[] = {
	{ PCI_DEVICE(PCI_VENDOR_ID_BROADCOM, 0x4727) },		/* BCM4313, 2.4 GHz */
	{ PCI_DEVICE(PCI_VENDOR_ID_BROADCOM, 0x4313) },		/* the same with an empty memory */
	{ PCI_DEVICE(PCI_VENDOR_ID_BROADCOM, 0x4353) },		/* BCM43224, both bands */
	{ PCI_DEVICE(PCI_VENDOR_ID_BROADCOM, 0x0576) },		/* the same, for one maker */
	{ PCI_DEVICE(PCI_VENDOR_ID_BROADCOM, 43224) },
	{ PCI_DEVICE(PCI_VENDOR_ID_BROADCOM, 0x4357) },		/* BCM43225, 2.4 GHz */
	{ 0 }
};
MODULE_DEVICE_TABLE(pci, brcmsmac_cards);

struct pci_driver brcmsmac_pci = {
	.name = "brcmsmac",
	.id_table = brcmsmac_cards,
	.probe = card_probe,
	.remove = card_remove,
	.suspend = card_suspend,
	.resume = card_resume,
};
module_pci_driver(brcmsmac_pci);
