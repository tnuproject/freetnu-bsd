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
 * The PCIe side of Broadcom's wireless chips, after nicpci.c, which brcmsmac
 * had of its own in Linux 3.2. What that did for the first revisions of the
 * core (below 8) is left out: no chip with this bus has them.
 */
#include "../../include/lx.h"
#include <linux/pci.h>
#include "bus.h"

/* registers of the core */
#define MDIO_CTL		0x128
#define  MDIO_CTL_ON		0x82		/* with a preamble, slow */
#define  MDIO_CTL_DONE		0x100
#define MDIO_DATA		0x12c
#define  MDIO_START		0x40000000
#define  MDIO_READ		0x20000000
#define  MDIO_WRITE		0x10000000
#define  MDIO_TA		0x00020000
#define  MDIO_REG(r)		((r) << 18)
#define  MDIO_DEV(d)		((d) << 22)	/* before revision 10 */
#define  MDIO_BLOCK		0x1f		/* from 10 on: this register chooses the device */
#define IND_ADDR		0x130
#define IND_DATA		0x134
#define SHADOW(word)		(0x800 + (word) * 2)	/* what the core read from the card's memory */

/* registers behind IND_ADDR */
#define PLP_STATUS		0x204
#define  PLP_STATUS_INVERTED	0x10
#define DLLP_PMTHRESH		0x128
#define  PMTHRESH_LONG_L1	0x01000000

/* devices behind MDIO_CTL */
#define SERDES_PLL		0x1d
#define  PLL_CTRL		1
#define  PLL_CTRL_FREQDET	0x4000
#define SERDES_RX		0x1f
#define  RX_CTRL		1
#define  RX_CTRL_FORCE		0x80
#define  RX_CTRL_INVERTED	0x40
#define SERDES_BLK1		0x801
#define  BLK1_MGMT1		0x17
#define  BLK1_MGMT3		0x19

static u32
ind_read(struct bcma_device *c, u32 r)
{
	bcma_write32(c, IND_ADDR, r);
	(void)bcma_read32(c, IND_ADDR);
	return (bcma_read32(c, IND_DATA));
}

static void
ind_write(struct bcma_device *c, u32 r, u32 v)
{
	bcma_write32(c, IND_ADDR, r);
	(void)bcma_read32(c, IND_ADDR);
	bcma_write32(c, IND_DATA, v);
}

static int
mdio_do(struct bcma_device *c, u32 what)
{
	int i;

	bcma_write32(c, MDIO_DATA, what | MDIO_START | MDIO_TA);
	udelay(10);
	for (i = 0; i < 200; i++) {
		if (bcma_read32(c, MDIO_CTL) & MDIO_CTL_DONE)
			return (0);
		udelay(100);
	}
	return (-ETIMEDOUT);
}

/* The transceiver, over two wires. *v is written, or gets what is read. */
static int
mdio(struct bcma_device *c, u32 dev, u32 reg, int write, u16 *v)
{
	u32 at;
	int e = 0;

	bcma_write32(c, MDIO_CTL, MDIO_CTL_ON);
	if (c->id.rev >= 10) {
		e = mdio_do(c, MDIO_WRITE | MDIO_REG(MDIO_BLOCK) | dev << 4);
		at = MDIO_REG(reg);
	} else
		at = MDIO_DEV(dev) | MDIO_REG(reg);
	if (e == 0)
		e = mdio_do(c, write ? at | MDIO_WRITE | *v : at | MDIO_READ);
	if (e == 0 && !write) {
		udelay(10);
		*v = bcma_read32(c, MDIO_DATA);
	}
	bcma_write32(c, MDIO_CTL, 0);
	return (e);
}

static void
mdio_write(struct bcma_device *c, u32 dev, u32 reg, u16 v)
{
	if (mdio(c, dev, reg, 1, &v) != 0)
		dev_warn(&c->dev, "its PCIe transceiver does not answer (%x, %x)\n", dev, reg);
}

/* What the core read from the card's memory at power on: put right where that is empty or old. */
void
bcma_pcie_setup(struct bcma_bus *b)
{
	struct bcma_device *c = b->pcie;
	u16 v = bcma_read16(c, SHADOW(0));

	/* which core this one is */
	if (v >> 12 != c->core_index)
		bcma_write16(c, SHADOW(0), (v & 0x0fff) | c->core_index << 12);
	/* it wakes up from the deepest sleep of the link without a reset of the slot */
	v = bcma_read16(c, SHADOW(5));
	if ((v & 0x8000) == 0)
		bcma_write16(c, SHADOW(5), v | 0x8000);
}

/* The polarity of the wires is what it is now: it is not to be guessed again, wrongly, when the link wakes up. */
void
bcma_pcie_attach(struct bcma_bus *b)
{
	struct bcma_device *c = b->pcie;
	u16 v;

	if (b->polarity == 0)
		b->polarity = RX_CTRL_FORCE | (ind_read(c, PLP_STATUS) & PLP_STATUS_INVERTED ? RX_CTRL_INVERTED : 0);
	mdio_write(c, SERDES_RX, RX_CTRL, b->polarity);
	if (mdio(c, SERDES_PLL, PLL_CTRL, 0, &v) == 0 && (v & PLL_CTRL_FREQDET))
		mdio_write(c, SERDES_PLL, PLL_CTRL, v & ~PLL_CTRL_FREQDET);
}

/* How long the link must be idle before it sleeps: long while the radio is on. */
static void
long_l1(struct bcma_device *c, bool on)
{
	u32 v = ind_read(c, DLLP_PMTHRESH);

	ind_write(c, DLLP_PMTHRESH, on ? v | PMTHRESH_LONG_L1 : v & ~PMTHRESH_LONG_L1);
	(void)ind_read(c, DLLP_PMTHRESH);
}

void bcma_host_pci_up(struct bcma_bus *b) { long_l1(b->pcie, true); }
void bcma_host_pci_down(struct bcma_bus *b) { long_l1(b->pcie, false); }

/* While it is joined to a network (up) the transceiver's PLL stays awake. */
void
bcma_core_pci_power_save(struct bcma_bus *b, bool up)
{
	struct bcma_device *c = b->pcie;

	if (c->id.rev >= 15 && c->id.rev <= 20) {
		mdio_write(c, SERDES_BLK1, BLK1_MGMT1, 0x7f64);
		mdio_write(c, SERDES_BLK1, BLK1_MGMT3, up ? 0x74 : 0x7c);
	} else if (c->id.rev == 21 || c->id.rev == 22) {
		mdio_write(c, SERDES_BLK1, BLK1_MGMT1, 0x7e65);
		mdio_write(c, SERDES_BLK1, BLK1_MGMT3, up ? 0x75 : 0x7d);
	}
}
