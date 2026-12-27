/* $OpenBSD: if_dwqe_pci.c,v 1.3 2023/11/11 16:50:25 stsp Exp $ */

/*
 * Copyright (c) 2023 Stefan Sperling <stsp@openbsd.org>
 *
 * Permission to use, copy, modify, and distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 *
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
 * WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
 * ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
 * WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
 * ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
 * OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 */

/*
 * Driver for the Intel Elkhart Lake ethernet controller.
 */
#ifdef __FreeTNU__
/* And for the Motorcomm YT6801: see yt6801_attach(). */
#endif

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/device.h>

#include <dev/pci/pcireg.h>
#include <dev/pci/pcivar.h>
#include <dev/pci/pcidevs.h>

#include <net/if.h>
#include <net/if_media.h>

#include <netinet/in.h>
#include <netinet/if_ether.h>

#include <dev/mii/miivar.h>

#include <dev/ic/dwqereg.h>
#include <dev/ic/dwqevar.h>

static const struct pci_matchid dwqe_pci_devices[] = {
	{ PCI_VENDOR_INTEL, PCI_PRODUCT_INTEL_EHL_PSE0_RGMII_1G	},
	{ PCI_VENDOR_INTEL, PCI_PRODUCT_INTEL_EHL_PSE0_SGMII_1G },
	{ PCI_VENDOR_INTEL, PCI_PRODUCT_INTEL_EHL_PSE0_SGMII_2G },
#if 0
	{ PCI_VENDOR_INTEL, PCI_PRODUCT_INTEL_EHL_PSE1_RGMII_1G },
#endif
	{ PCI_VENDOR_INTEL, PCI_PRODUCT_INTEL_EHL_PSE1_SGMII_1G },
	{ PCI_VENDOR_INTEL, PCI_PRODUCT_INTEL_EHL_PSE1_SGMII_2G },
};

struct dwqe_pci_softc {
	struct dwqe_softc	sc_sc;
	pci_chipset_tag_t	sc_pct;
	pcitag_t		sc_pcitag;
	bus_size_t		sc_mapsize;
#ifdef __FreeTNU__
	bus_space_handle_t	sc_glue;	/* YT6801: all of its registers */
	int			sc_yt6801;
#endif
};

#ifdef __FreeTNU__
/*
 * Motorcomm YT6801: this MAC with a PHY in one chip, behind registers of
 * its own.  OpenBSD has no driver for it.  The MAC starts at 0x2000.
 */
#define PCI_VENDOR_MOTORCOMM		0x1f0a
#define PCI_PRODUCT_MOTORCOMM_YT6801	0x6801

#define YT_PHY_CTRL		0x1004
#define  YT_PHY_CTRL_RUN	(1 << 0)	/* clear: PHY and MDIO held in reset */
#define YT_WAKE_CTRL		0x1010
#define  YT_WAKE_CTRL_OFF	(1 << 0)	/* clear: no interrupt gets out */
#define YT_MGMT_INTR		0x1100
#define YT_INTR_MODERATION	0x1108
#define  YT_INTR_MODERATION_US(rx, tx)	((rx) | (tx) << 16)
#define YT_FUSE_CMD		0x1500
#define  YT_FUSE_CMD_READ	0x1
#define  YT_FUSE_CMD_GO		(1 << 2)
#define  YT_FUSE_CMD_ADDR(x)	((x) << 8)
#define YT_FUSE_RESULT		0x1504
#define  YT_FUSE_RESULT_DONE	(1 << 1)
#define  YT_FUSE_RESULT_BYTE(x)	((x) >> 24)
#define YT_RESET		0x152c
#define  YT_RESET_OFF		(1U << 31)
#define YT_MAC			0x2000

/*
 * The fuses hold a list of registers with their values, from byte 18 on:
 * two bytes of address, four of value; address 0 ends it.
 */
#define YT_FUSE_LIST		18
#define YT_FUSE_LIST_LEN	39
#define YT_FUSE_ENTRY		6
#define YT_MAC_ADDR_LO		0x1520
#define YT_MAC_ADDR_HI		0x1524

int	yt6801_attach(struct dwqe_pci_softc *, struct pci_attach_args *);
int	yt6801_fuse(struct dwqe_pci_softc *, int, uint8_t *);
int	yt6801_lladdr(struct dwqe_pci_softc *, uint8_t *);
void	yt6801_start(struct dwqe_pci_softc *);
int	dwqe_pci_activate(struct device *, int);

#define YREAD(psc, r)							\
	bus_space_read_4((psc)->sc_sc.sc_iot, (psc)->sc_glue, (r))
#define YWRITE(psc, r, v)						\
	bus_space_write_4((psc)->sc_sc.sc_iot, (psc)->sc_glue, (r), (v))

int
yt6801_fuse(struct dwqe_pci_softc *psc, int byte, uint8_t *val)
{
	uint32_t reg;
	int n;

	YWRITE(psc, YT_FUSE_CMD,
	    YT_FUSE_CMD_READ | YT_FUSE_CMD_ADDR(byte) | YT_FUSE_CMD_GO);
	for (n = 0; n < 2000; n++) {
		reg = YREAD(psc, YT_FUSE_RESULT);
		if (reg & YT_FUSE_RESULT_DONE) {
			*val = YT_FUSE_RESULT_BYTE(reg);
			return (0);
		}
		delay(10);
	}
	return (ETIMEDOUT);
}

int
yt6801_lladdr(struct dwqe_pci_softc *psc, uint8_t *lladdr)
{
	uint8_t e[YT_FUSE_ENTRY];
	uint32_t value;
	int i, j, reg, found = 0;

	for (i = 0; i < YT_FUSE_LIST_LEN && found != 3; i++) {
		for (j = 0; j < YT_FUSE_ENTRY; j++) {
			if (yt6801_fuse(psc,
			    YT_FUSE_LIST + i * YT_FUSE_ENTRY + j, &e[j]))
				return (ETIMEDOUT);
		}
		reg = e[0] | e[1] << 8;
		value = e[2] | e[3] << 8 | e[4] << 16 | (uint32_t)e[5] << 24;
		if (reg == 0)
			break;
		if (reg == YT_MAC_ADDR_HI) {
			lladdr[0] = value >> 8;
			lladdr[1] = value;
			found |= 1;
		} else if (reg == YT_MAC_ADDR_LO) {
			lladdr[2] = value >> 24;
			lladdr[3] = value >> 16;
			lladdr[4] = value >> 8;
			lladdr[5] = value;
			found |= 2;
		}
	}
	if (found != 3 || ETHER_IS_MULTICAST(lladdr) ||
	    ETHER_IS_ANYADDR(lladdr))
		return (ENOENT);
	return (0);
}

/* After power has come (back). */
void
yt6801_start(struct dwqe_pci_softc *psc)
{
	YWRITE(psc, YT_PHY_CTRL, YREAD(psc, YT_PHY_CTRL) | YT_PHY_CTRL_RUN);
	YWRITE(psc, YT_MGMT_INTR, 0);
	YWRITE(psc, YT_INTR_MODERATION, YT_INTR_MODERATION_US(200, 200));
	YWRITE(psc, YT_WAKE_CTRL, YT_WAKE_CTRL_OFF);
}

int
yt6801_attach(struct dwqe_pci_softc *psc, struct pci_attach_args *pa)
{
	struct dwqe_softc *sc = &psc->sc_sc;
	pcireg_t reg;
	int off;

	psc->sc_yt6801 = 1;
	psc->sc_glue = sc->sc_ioh;
	if (bus_space_subregion(sc->sc_iot, psc->sc_glue, YT_MAC,
	    psc->sc_mapsize - YT_MAC, &sc->sc_ioh)) {
		printf(": can't map the MAC\n");
		return (ENXIO);
	}

	/* On some cards no MSI arrives while the link may go to L1. */
	if (pci_get_capability(pa->pa_pc, pa->pa_tag, PCI_CAP_PCIEXPRESS,
	    &off, NULL)) {
		reg = pci_conf_read(pa->pa_pc, pa->pa_tag,
		    off + PCI_PCIE_LCSR);
		pci_conf_write(pa->pa_pc, pa->pa_tag, off + PCI_PCIE_LCSR,
		    reg & ~(PCI_PCIE_LCSR_ASPM_L0S | PCI_PCIE_LCSR_ASPM_L1));
	}

	reg = YREAD(psc, YT_RESET);
	YWRITE(psc, YT_RESET, reg & ~YT_RESET_OFF);
	YWRITE(psc, YT_RESET, reg | YT_RESET_OFF);
	yt6801_start(psc);
	/* Before this the fuses read as zeroes. */
	delay(5000);

	if (yt6801_lladdr(psc, sc->sc_lladdr))
		ether_fakeaddr(&sc->sc_ac.ac_if);

	sc->sc_phy_mode = DWQE_PHY_MODE_UNKNOWN;
	sc->sc_clk = GMAC_MAC_MDIO_ADDR_CR_20_35;
	sc->sc_clkrate = 25000000;
	sc->sc_mixed_burst = 1;
	return (0);
}

int
dwqe_pci_activate(struct device *self, int act)
{
	struct dwqe_pci_softc *psc = (void *)self;
	struct dwqe_softc *sc = &psc->sc_sc;

	if (sc->sc_ih == NULL)
		return (0);
	if (act == DVACT_RESUME && psc->sc_yt6801)
		yt6801_start(psc);
	return (dwqe_activate(sc, act));
}
#endif

int
dwqe_pci_match(struct device *parent, void *cfdata, void *aux)
{
	struct pci_attach_args *pa = aux;
#ifdef __FreeTNU__
	if (PCI_VENDOR(pa->pa_id) == PCI_VENDOR_MOTORCOMM &&
	    PCI_PRODUCT(pa->pa_id) == PCI_PRODUCT_MOTORCOMM_YT6801)
		return (1);
#endif
	return pci_matchbyid(pa, dwqe_pci_devices, nitems(dwqe_pci_devices));
}

void
dwqe_pci_attach(struct device *parent, struct device *self, void *aux)
{
	struct pci_attach_args *pa = aux;
	struct dwqe_pci_softc *psc = (void *)self;
	struct dwqe_softc *sc = &psc->sc_sc;
	pci_intr_handle_t ih;
	pcireg_t memtype;
	int err;
	const char *intrstr;

	psc->sc_pct = pa->pa_pc;
	psc->sc_pcitag = pa->pa_tag;

	sc->sc_dmat = pa->pa_dmat;

	memtype = pci_mapreg_type(pa->pa_pc, pa->pa_tag, PCI_MAPREG_START);
	err = pci_mapreg_map(pa, PCI_MAPREG_START, memtype, 0,
	    &sc->sc_iot, &sc->sc_ioh, NULL, &psc->sc_mapsize, 0);
	if (err) {
		printf("%s: can't map mem space\n", DEVNAME(sc));
		return;
	}

	if (pci_intr_map_msi(pa, &ih) && pci_intr_map(pa, &ih)) {
		printf("%s: can't map interrupt\n", DEVNAME(sc));
		return;
	}

	intrstr = pci_intr_string(psc->sc_pct, ih);
	sc->sc_ih = pci_intr_establish(pa->pa_pc, ih, IPL_NET | IPL_MPSAFE,
	    dwqe_intr, psc, sc->sc_dev.dv_xname);
	if (sc->sc_ih == NULL) {
		printf(": can't establish interrupt");
		if (intrstr != NULL)
			printf(" at %s", intrstr);
		printf("\n");
		return;
	}

	switch (PCI_PRODUCT(pa->pa_id)) {
	case PCI_PRODUCT_INTEL_EHL_PSE0_RGMII_1G:
		sc->sc_phy_mode = DWQE_PHY_MODE_RGMII_ID;
		sc->sc_clk = GMAC_MAC_MDIO_ADDR_CR_250_300;
		sc->sc_clkrate = 200000000;
		break;
	case PCI_PRODUCT_INTEL_EHL_PSE0_SGMII_1G:
	case PCI_PRODUCT_INTEL_EHL_PSE0_SGMII_2G:
	case PCI_PRODUCT_INTEL_EHL_PSE1_SGMII_1G:
	case PCI_PRODUCT_INTEL_EHL_PSE1_SGMII_2G:
		sc->sc_phy_mode = DWQE_PHY_MODE_SGMII;
		sc->sc_clk = GMAC_MAC_MDIO_ADDR_CR_250_300;
		sc->sc_clkrate = 200000000;
		break;
	default:
		sc->sc_phy_mode = DWQE_PHY_MODE_UNKNOWN;
		break;
	}
#ifdef __FreeTNU__
	if (PCI_VENDOR(pa->pa_id) == PCI_VENDOR_MOTORCOMM &&
	    yt6801_attach(psc, pa) != 0) {
		pci_intr_disestablish(psc->sc_pct, sc->sc_ih);
		sc->sc_ih = NULL;
		return;
	}
#endif

	sc->sc_phyloc = MII_PHY_ANY;
	sc->sc_8xpbl = 1;
	sc->sc_txpbl = 32;
	sc->sc_rxpbl = 32;
	sc->sc_txfifo_size = 32768;
	sc->sc_rxfifo_size = 32768;

#ifdef __FreeTNU__
	/* The Motorcomm says itself how large its queues are. */
	if (psc->sc_yt6801)
		sc->sc_txfifo_size = sc->sc_rxfifo_size = 0;
#endif

	sc->sc_axi_config = 1;
	sc->sc_wr_osr_lmt = 1;
	sc->sc_rd_osr_lmt = 1;
	sc->sc_blen[0] = 4;
	sc->sc_blen[1] = 8;
	sc->sc_blen[2] = 16;

#ifdef __FreeTNU__
	if (psc->sc_yt6801)
		sc->sc_blen[3] = 32;
	else
#endif
	dwqe_lladdr_read(sc, sc->sc_lladdr);

	dwqe_reset(sc);
	dwqe_attach(sc);
}

const struct cfattach dwqe_pci_ca = {
#ifdef __FreeTNU__
	sizeof(struct dwqe_pci_softc), dwqe_pci_match, dwqe_pci_attach, NULL,
	dwqe_pci_activate
#else
	sizeof(struct dwqe_softc), dwqe_pci_match, dwqe_pci_attach
#endif
};
