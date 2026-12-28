/*
 * Copyright (c) 2026 The FreeTNU project
 * Copyright (c) 2010, 2015 Damien Bergamini <damien.bergamini@free.fr>
 * Copyright (c) 2015 Stefan Sperling <stsp@openbsd.org>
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
 * Realtek RTL8191SE and RTL8192SE: the 802.11n mini cards of the laptops of
 * 2009 to 2011.
 *
 * Its USB sister is rsu(4), whose firmware joins networks by itself; on PCI
 * Express the same chip leaves that to us, so this driver looks like rtwn(4),
 * from which the shape of the rings and of the state machine comes.  What is
 * the chip's own: its processor starts only when the driver has sent it three
 * pieces of firmware as if they were packets, and that firmware then chooses
 * the rate of every data frame.
 *
 * As with rtwn(4) it is an 802.11b/g card here: net80211 does the encryption,
 * and nothing is sent as a bundle.
 */
#include "bpfilter.h"

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/sockio.h>
#include <sys/mbuf.h>
#include <sys/socket.h>
#include <sys/device.h>
#include <sys/malloc.h>
#include <sys/task.h>
#include <sys/timeout.h>
#include <sys/endian.h>

#include <machine/bus.h>
#include <machine/intr.h>

#if NBPFILTER > 0
#include <net/bpf.h>
#endif
#include <net/if.h>
#include <net/if_dl.h>
#include <net/if_media.h>

#include <netinet/in.h>
#include <netinet/if_ether.h>

#include <net80211/ieee80211_var.h>

#include <dev/pci/pcireg.h>
#include <dev/pci/pcivar.h>
#include <dev/pci/pcidevs.h>

#include "if_rsetab.h"

#define RSE_FIRMWARE		"rtlwifi/rtl8192sefw.bin"

/* The registers. */
#define RSE_ISO_CTRL		0x000
#define RSE_FUNC_EN		0x002
#define  RSE_FUNC_RESET		0x0100	/* 0: the PCIe side in reset */
#define  RSE_FUNC_CPUEN		0x0400
#define  RSE_FUNC_DCORE		0x0800
#define  RSE_FUNC_EFUSE		0x2000
#define  RSE_FUNC_REG		0x8000
#define RSE_PMC_FSM		0x004
#define RSE_SYS_CLKR		0x008
#define  RSE_CLK_CPU		0x04
#define RSE_EPROM_CMD		0x00a
#define  RSE_EPROM_93C46	0x10
#define  RSE_EPROM_LOADED	0x20
#define RSE_AFE_MISC		0x010
#define RSE_SPS1_CTRL		0x018
#define RSE_RF_CTRL		0x01f
#define RSE_LDOA15		0x020
#define RSE_LDOV12D		0x021
#define RSE_AFE_XTAL		0x026
#define RSE_AFE_PLL		0x028
#define RSE_EFUSE_CTRL		0x030
#define RSE_EFUSE_TEST		0x034
#define RSE_CMDR		0x040
#define  RSE_CMDR_TXDMA		0x10
#define RSE_TXPAUSE		0x042
#define RSE_LBKMD		0x043
#define RSE_TCR			0x044
#define  RSE_TCR_IMEM_DONE	0x01
#define  RSE_TCR_IMEM_OK	0x02
#define  RSE_TCR_EMEM_DONE	0x04
#define  RSE_TCR_EMEM_OK	0x08
#define  RSE_TCR_DMEM_DONE	0x10
#define  RSE_TCR_IMEM_READY	0x20
#define  RSE_TCR_FWREADY	0x80
#define  RSE_TCR_TXDMA_INIT	0xc0	/* what it reads when TX DMA is up */
#define  RSE_TCR_TSFEN		0x00000100
#define  RSE_TCR_ICV		0x00080000
#define  RSE_TCR_PRE2FULL	0x00800000
#define RSE_RCR			0x048
#define  RSE_RCR_AAP		0x00000001	/* everything */
#define  RSE_RCR_APM		0x00000002	/* what is for us */
#define  RSE_RCR_AM		0x00000004
#define  RSE_RCR_AB		0x00000008
#define  RSE_RCR_ACRC32		0x00000020	/* broken ones too */
#define  RSE_RCR_AICV		0x00001000
#define  RSE_RCR_FIFO7		0x0000e000
#define  RSE_RCR_APP_ICV	0x00010000
#define  RSE_RCR_APP_MIC	0x00020000
#define  RSE_RCR_ADF		0x00040000	/* data */
#define  RSE_RCR_ACF		0x00080000	/* control */
#define  RSE_RCR_AMF		0x00100000	/* management */
#define  RSE_RCR_APWRMGT	0x00400000
#define  RSE_RCR_CBSSID		0x00800000	/* only of our network */
#define  RSE_RCR_PHYST		0x03000000
#define  RSE_RCR_APPFCS		0x80000000
#define RSE_MSR			0x04c
#define  RSE_MSR_LINK		0x03
#define  RSE_MSR_STA		0x02
#define RSE_MACID		0x050
#define RSE_BSSID		0x058
#define RSE_SLOT		0x089
#define RSE_SIFS_CCK		0x08c
#define RSE_SIFS_OFDM		0x08e
#define RSE_ACK_TIMEOUT		0x091
#define RSE_BCN_INTERVAL	0x094
#define RSE_ATIMWND		0x096
#define RSE_MLT			0x09d
#define RSE_RQPN		0x0a0
#define RSE_RXDRVINFO		0x0b6
#define RSE_RXDMA		0x0bd
#define RSE_FW_RSVD_PG		0x0d8
#define RSE_TXDESC_MSK		0x0dc
#define RSE_INIMCS		0x160
#define RSE_INIRTSMCS		0x180
#define RSE_RRSR		0x181
#define RSE_ARFR		0x184
#define RSE_AGGLEN_H		0x1a7
#define RSE_AGGLEN_L		0x1a8
#define RSE_DARFRC		0x1b0
#define RSE_RARFRC		0x1b8
#define RSE_EDCA_VO		0x1d0
#define RSE_EDCA_VI		0x1d4
#define RSE_EDCA_BE		0x1d8
#define RSE_EDCA_BK		0x1dc
#define RSE_RETRY_LIMIT		0x1f4
#define RSE_SG_RATE		0x1f6
#define RSE_BW_OPMODE		0x203
#define  RSE_BW_20MHZ		0x04
#define RSE_NAV_PROT		0x234
#define RSE_CFEND_TH		0x236
#define RSE_AMPDU_SPACE		0x237
#define RSE_TXOP_STALL		0x238
#define RSE_SECR		0x250
#define RSE_RATEMASK		0x2c4
#define RSE_FWCMD		0x2c0
#define  RSE_FWCMD_RA_INIT	0xfd000026
#define  RSE_FWCMD_RA_MASK	0xfd0000a2
#define RSE_GPIO_IN		0x2ec
#define RSE_GPIO_IO_SEL		0x2ee
#define  RSE_GPIO_RADIO		0x08	/* the switch of the laptop */
#define RSE_PINMUX		0x2f1
#define  RSE_PINMUX_EN		0x08
#define RSE_LEDCFG		0x2f2
#define RSE_IMR			0x300
#define RSE_ISR			0x308
#define  RSE_INT_ROK		0x0001
#define  RSE_INT_TX(q)		(rse_int_tx[q])
#define  RSE_INT_CMD		0x0080
#define  RSE_INT_RXCMD		0x0400
#define  RSE_INT_RDU		0x0800	/* no free receive descriptor */
#define  RSE_INT_RXFOVW		0x1000
#define RSE_FWMAP		0x364	/* what the firmware looks after */
#define  RSE_FWMAP_DIG		0x0001	/* the gain while receiving */
#define  RSE_FWMAP_SS		0x0004
#define  RSE_FWMAP_RA_INIT	0x0008
#define RSE_DBG_PORT		0x37f
#define RSE_TP_POLL		0x500
#define RSE_RXCMD_BASE		0x538
#define RSE_RX_BASE		0x53c
#define RSE_RPWM		0x561
#define RSE_PHY_CCA		0x803

/* Baseband registers, always 32 bits wide. */
#define RSE_BB_RFMOD		0x800
#define  RSE_RFMOD_40MHZ	0x00000001
#define  RSE_RFMOD_CCK		0x01000000
#define  RSE_RFMOD_OFDM		0x02000000
#define RSE_BB_TXGAIN		0x80c
#define RSE_BB_HSSI1(p)		(0x820 + (p) * 8)
#define RSE_BB_HSSI2(p)		(0x824 + (p) * 8)
#define RSE_BB_LSSI(p)		(0x840 + (p) * 4)
#define RSE_BB_RFENV_OE(p)	(0x860 + (p) * 4)
#define RSE_BB_RFENV_SW		0x870
#define RSE_BB_ANAPAR2		0x884
#define RSE_BB_RB(p)		(0x8a0 + (p) * 4)
#define RSE_BB_RBPI(p)		(0x8b8 + (p) * 4)
#define RSE_BB_RFMOD1		0x900
#define RSE_BB_CCA		0xa08
#define RSE_BB_RXPATH		0xc04
#define RSE_BB_AGC(p)		(0xc50 + (p) * 8)
#define RSE_BB_RXPATH1		0xd04
#define RSE_BB_TXAGC_CCK	0xe08

/* Registers of the radio, behind the baseband. */
#define RSE_RF_IPA		0x15
#define RSE_RF_CHNLBW		0x18
#define  RSE_CHNLBW_20MHZ	0x00400

/* What is burnt into the chip. */
#define RSE_ROM_SIZE		128
#define RSE_ROM_ID		0x8129
#define RSE_ROM_MACADDR		0x12
#define RSE_ROM_TXPOWER		0x50
#define RSE_ROM_HT20_DIFF	0x62
#define RSE_ROM_OFDM_DIFF	0x65
#define RSE_ROM_PWRGROUP	0x67
#define RSE_ROM_REGULATORY	0x6d
#define RSE_ROM_VERSION		0x7c
#define RSE_ROM_BOARD		0x7e
#define RSE_EFUSE_SIZE		512
#define RSE_EFUSE_CLASS		506

/* The firmware file: this, the code of two memories. */
struct rse_fw_hdr {
	uint16_t	signature;
	uint16_t	version;
	uint32_t	dmem_size;
	uint32_t	imem_size;
	uint32_t	emem_size;
	uint32_t	priv_size;
	uint32_t	reserved[3];
	/* what follows is the third piece, the driver fills in two bytes */
	uint8_t		priv[48];
#define RSE_FWPRIV_HCI		2
#define  RSE_HCI_PCIE		0x01
#define RSE_FWPRIV_RF		6
} __packed;
#define RSE_FW_MAX		0xff00

struct rse_tx_desc {
	uint32_t	dw0;
#define RSE_TXDW0_LEN(n)	(n)
#define RSE_TXDW0_OFFSET(n)	((n) << 16)
#define RSE_TXDW0_LAST		0x04000000
#define RSE_TXDW0_FIRST		0x08000000
#define RSE_TXDW0_LINIP		0x10000000
#define RSE_TXDW0_OWN		0x80000000
	uint32_t	dw1;
#define RSE_TXDW1_QSEL(q)	((q) << 8)
#define RSE_TXDW1_NONQOS	0x00010000
	uint32_t	dw2;
	uint32_t	dw3;
#define RSE_TXDW3_SEQ(n)	((n) << 16)
	uint32_t	dw4;
#define RSE_TXDW4_RTSRATE(r)	(r)
#define RSE_TXDW4_CTS		0x00000800
#define RSE_TXDW4_RTS		0x00001000
#define RSE_TXDW4_RAID(n)	((n) << 13)
#define RSE_TXDW4_USERRATE	0x80000000
	uint32_t	dw5;
#define RSE_TXDW5_RATE(r)	((r) << 9)
#define RSE_TXDW5_FALLBACK	0x001f0000
	uint32_t	dw6;
	uint32_t	bufsize;
	uint32_t	bufaddr;
	uint32_t	next;
	uint32_t	reserved[6];
} __packed;

struct rse_rx_desc {
	uint32_t	dw0;
#define RSE_RXDW0_LEN(x)	((x) & 0x3fff)
#define RSE_RXDW0_CRCERR	0x00004000
#define RSE_RXDW0_ICVERR	0x00008000
#define RSE_RXDW0_INFO(x)	((((x) >> 16) & 0xf) * 8)
#define RSE_RXDW0_SHIFT(x)	(((x) >> 24) & 0x3)
#define RSE_RXDW0_PHYST		0x04000000
#define RSE_RXDW0_EOR		0x40000000
#define RSE_RXDW0_OWN		0x80000000
	uint32_t	dw1;
	uint32_t	dw2;
	uint32_t	dw3;
#define RSE_RXDW3_RATE(x)	((x) & 0x3f)
#define RSE_RXDW3_HT		0x00000040
	uint32_t	dw4;
	uint32_t	tsf;
	uint32_t	bufaddr;
	uint32_t	reserved;
} __packed;

/* The rates by the chip's numbers. */
#define RSE_RATE_CCK1		0
#define RSE_RATE_CCK11		3
#define RSE_RATE_OFDM6		4
#define RSE_RATE_OFDM24		8
#define RSE_RATE_OFDM54		11
/* sets of rates of the firmware */
#define RSE_RAID_BG		4
#define RSE_RAID_B		6
#define RSE_RAID_FIXED		7

/* The queues, as TP_POLL counts them. */
enum {
	RSE_Q_BK, RSE_Q_BE, RSE_Q_VI, RSE_Q_VO, RSE_Q_BEACON, RSE_Q_CMD,
	RSE_Q_MGT, RSE_Q_HIGH, RSE_Q_HCCA, RSE_NTXQ
};
static const uint16_t rse_q_base[RSE_NTXQ] = {
	0x530, 0x52c, 0x528, 0x524, 0x534, 0x51c, 0x518, 0x514, 0x520
};
/* ... and how the firmware calls them */
static const uint8_t rse_q_sel[RSE_NTXQ] = {
	2, 0, 5, 6, 0x10, 0x13, 0x12, 0x11, 0
};
static const uint32_t rse_int_tx[RSE_NTXQ] = {
	0x0010, 0x0008, 0x0004, 0x0002, 0, 0x0080, 0x0040, 0x0100, 0x0020
};
#define RSE_INTRS	(0x01ff | RSE_INT_RXCMD | RSE_INT_RDU | RSE_INT_RXFOVW)

#define RSE_NTXDESC		64	/* a page a ring */
#define RSE_NRXDESC		128
#define RSE_NCMDDESC		8

#define RSE_TXRING(q)		((q) * RSE_NTXDESC * sizeof(struct rse_tx_desc))
#define RSE_RXRING		RSE_TXRING(RSE_NTXQ)
#define RSE_CMDRING		(RSE_RXRING +				\
				 RSE_NRXDESC * sizeof(struct rse_rx_desc))
#define RSE_CMDBUF		(RSE_CMDRING + PAGE_SIZE)
#define RSE_RINGS_SIZE		(RSE_CMDBUF + PAGE_SIZE)

struct rse_dma {
	bus_dmamap_t		map;
	bus_dma_segment_t	seg;
	int			nsegs;
	caddr_t			vaddr;
	bus_size_t		size;
};

struct rse_tx_data {
	bus_dmamap_t		map;
	struct mbuf		*m;
	struct ieee80211_node	*ni;
};

struct rse_tx_ring {
	struct rse_tx_desc	*desc;
	struct rse_tx_data	data[RSE_NTXDESC];
	int			cur;
	int			tail;
	int			queued;
};

struct rse_rx_data {
	bus_dmamap_t		map;
	struct mbuf		*m;
};

struct rse_softc {
	struct device		sc_dev;
	struct ieee80211com	sc_ic;
	int			(*sc_newstate)(struct ieee80211com *,
				    enum ieee80211_state, int);
	struct task		sc_init_task;
	struct timeout		sc_scan_to;

	pci_chipset_tag_t	sc_pc;
	pcitag_t		sc_tag;
	void			*sc_ih;
	bus_dma_tag_t		sc_dmat;
	bus_space_tag_t		sc_st;
	bus_space_handle_t	sc_sh;
	bus_size_t		sc_mapsize;

	int			sc_flags;
#define RSE_FLAG_BUSY		0x01
#define RSE_FLAG_ATTACHED	0x02
#define RSE_FLAG_POWERED	0x04
	int			sc_tx_timer;
	int			sc_cut;		/* 0: the first chips */
	int			sc_ntx;
	int			sc_nrx;
	int			sc_weak;	/* its amplifier needs more */
	int			sc_fwver;
	uint16_t		sc_fwmap;
	uint32_t		sc_chnlbw[2];
	uint32_t		sc_pg[4][7];
	int			sc_npg;
	uint8_t			sc_rom[RSE_ROM_SIZE];

	struct rse_dma		sc_rings;
	struct rse_dma		sc_fwdma;
	struct rse_tx_ring	sc_txq[RSE_NTXQ];
	int			sc_qfull;
	struct rse_rx_desc	*sc_rxdesc;
	struct rse_rx_data	sc_rxdata[RSE_NRXDESC];
	int			sc_rxcur;
	struct rse_rx_desc	*sc_cmddesc;
};

int	rse_match(struct device *, void *, void *);
void	rse_attach(struct device *, struct device *, void *);
int	rse_detach(struct device *, int);
int	rse_activate(struct device *, int);

const struct cfattach rse_ca = {
	sizeof(struct rse_softc), rse_match, rse_attach, rse_detach,
	rse_activate
};

struct cfdriver rse_cd = {
	NULL, "rse", DV_IFNET
};

int	rse_init(struct ifnet *);
void	rse_stop(struct ifnet *);

static uint8_t
rse_read_1(struct rse_softc *sc, bus_size_t reg)
{
	return (bus_space_read_1(sc->sc_st, sc->sc_sh, reg));
}

static uint16_t
rse_read_2(struct rse_softc *sc, bus_size_t reg)
{
	return (bus_space_read_2(sc->sc_st, sc->sc_sh, reg));
}

static uint32_t
rse_read_4(struct rse_softc *sc, bus_size_t reg)
{
	return (bus_space_read_4(sc->sc_st, sc->sc_sh, reg));
}

static void
rse_write_1(struct rse_softc *sc, bus_size_t reg, uint8_t val)
{
	bus_space_write_1(sc->sc_st, sc->sc_sh, reg, val);
}

static void
rse_write_2(struct rse_softc *sc, bus_size_t reg, uint16_t val)
{
	bus_space_write_2(sc->sc_st, sc->sc_sh, reg, val);
}

static void
rse_write_4(struct rse_softc *sc, bus_size_t reg, uint32_t val)
{
	bus_space_write_4(sc->sc_st, sc->sc_sh, reg, val);
}

#define RSE_SET_1(sc, reg, bits)					\
	rse_write_1(sc, reg, rse_read_1(sc, reg) | (bits))
#define RSE_CLR_1(sc, reg, bits)					\
	rse_write_1(sc, reg, rse_read_1(sc, reg) & ~(bits))
#define RSE_SET_2(sc, reg, bits)					\
	rse_write_2(sc, reg, rse_read_2(sc, reg) | (bits))
#define RSE_CLR_2(sc, reg, bits)					\
	rse_write_2(sc, reg, rse_read_2(sc, reg) & ~(bits))
#define RSE_SET_4(sc, reg, bits)					\
	rse_write_4(sc, reg, rse_read_4(sc, reg) | (bits))

/* Writes the bits of the mask, the value counted from its lowest bit. */
static void
rse_bb_set(struct rse_softc *sc, uint32_t reg, uint32_t mask, uint32_t val)
{
	if (mask != 0xffffffff)
		val = (rse_read_4(sc, reg) & ~mask) |
		    ((val << (ffs(mask) - 1)) & mask);
	rse_write_4(sc, reg, val);
}

static void
rse_rf_write(struct rse_softc *sc, int path, uint32_t reg, uint32_t val)
{
	rse_write_4(sc, RSE_BB_LSSI(path),
	    (reg & 0x3f) << 20 | (val & 0xfffff));
	DELAY(1);
}

static uint32_t
rse_rf_read(struct rse_softc *sc, int path, uint32_t reg)
{
	uint32_t a, val;

	a = rse_read_4(sc, RSE_BB_HSSI2(0));
	val = path == 0 ? a : rse_read_4(sc, RSE_BB_HSSI2(path));
	val = (val & ~0x7f800000) | (reg & 0x3f) << 23 | 0x80000000;

	/* the edge of the topmost bit starts it */
	rse_write_4(sc, RSE_BB_HSSI2(0), a & ~0x80000000);
	DELAY(1000);
	rse_write_4(sc, RSE_BB_HSSI2(path), val);
	DELAY(1000);
	rse_write_4(sc, RSE_BB_HSSI2(0), a | 0x80000000);
	DELAY(1000);

	if (rse_read_4(sc, RSE_BB_HSSI1(path)) & 0x100)
		val = rse_read_4(sc, RSE_BB_RBPI(path));
	else
		val = rse_read_4(sc, RSE_BB_RB(path));
	return (val & 0xfffff);
}

/* The numbers of a list that are pauses. */
static int
rse_tab_pause(uint32_t reg)
{
	switch (reg) {
	case 0xfe:
		tsleep_nsec(&nowake, 0, "rsewait", MSEC_TO_NSEC(50));
		return (1);
	case 0xfd:
		DELAY(5000);
		return (1);
	case 0xfc:
		DELAY(1000);
		return (1);
	case 0xfb:
		DELAY(50);
		return (1);
	case 0xfa:
		DELAY(5);
		return (1);
	case 0xf9:
		DELAY(1);
		return (1);
	}
	return (0);
}

/*
 * Memory the card reads and writes.
 */
static void
rse_dma_free(struct rse_softc *sc, struct rse_dma *dma)
{
	if (dma->map == NULL)
		return;
	if (dma->vaddr != NULL) {
		bus_dmamap_unload(sc->sc_dmat, dma->map);
		bus_dmamem_unmap(sc->sc_dmat, dma->vaddr, dma->size);
		bus_dmamem_free(sc->sc_dmat, &dma->seg, dma->nsegs);
		dma->vaddr = NULL;
	}
	bus_dmamap_destroy(sc->sc_dmat, dma->map);
	dma->map = NULL;
}

static int
rse_dma_alloc(struct rse_softc *sc, struct rse_dma *dma, bus_size_t size)
{
	int error;

	dma->size = size;
	dma->vaddr = NULL;
	error = bus_dmamap_create(sc->sc_dmat, size, 1, size, 0,
	    BUS_DMA_NOWAIT, &dma->map);
	if (error != 0) {
		dma->map = NULL;
		return (error);
	}
	error = bus_dmamem_alloc(sc->sc_dmat, size, PAGE_SIZE, 0, &dma->seg, 1,
	    &dma->nsegs, BUS_DMA_NOWAIT | BUS_DMA_ZERO);
	if (error != 0)
		goto fail;
	error = bus_dmamem_map(sc->sc_dmat, &dma->seg, dma->nsegs, size,
	    &dma->vaddr, BUS_DMA_NOWAIT | BUS_DMA_COHERENT);
	if (error != 0) {
		bus_dmamem_free(sc->sc_dmat, &dma->seg, dma->nsegs);
		dma->vaddr = NULL;
		goto fail;
	}
	error = bus_dmamap_load(sc->sc_dmat, dma->map, dma->vaddr, size, NULL,
	    BUS_DMA_NOWAIT);
	if (error != 0)
		goto fail;
	return (0);
fail:
	rse_dma_free(sc, dma);
	return (error);
}

static void
rse_rx_give(struct rse_softc *sc, int i)
{
	struct rse_rx_desc *d = &sc->sc_rxdesc[i];

	d->bufaddr = htole32(sc->sc_rxdata[i].map->dm_segs[0].ds_addr);
	d->dw1 = d->dw2 = d->dw3 = 0;
	bus_space_barrier(sc->sc_st, sc->sc_sh, 0, sc->sc_mapsize,
	    BUS_SPACE_BARRIER_WRITE);
	d->dw0 = htole32(RSE_RXDW0_OWN | MCLBYTES |
	    (i == RSE_NRXDESC - 1 ? RSE_RXDW0_EOR : 0));
}

static void
rse_cmd_give(struct rse_softc *sc, int i)
{
	struct rse_rx_desc *d = &sc->sc_cmddesc[i];

	d->bufaddr = htole32(sc->sc_rings.map->dm_segs[0].ds_addr +
	    RSE_CMDBUF);
	d->dw0 = htole32(RSE_RXDW0_OWN | MCLBYTES |
	    (i == RSE_NCMDDESC - 1 ? RSE_RXDW0_EOR : 0));
}

/* Everything as it was before the first frame; the card is stopped. */
static void
rse_reset_rings(struct rse_softc *sc)
{
	struct ieee80211com *ic = &sc->sc_ic;
	bus_addr_t pa = sc->sc_rings.map->dm_segs[0].ds_addr;
	struct rse_tx_ring *txq;
	struct rse_tx_data *data;
	int i, q;

	for (q = 0; q < RSE_NTXQ; q++) {
		txq = &sc->sc_txq[q];
		for (i = 0; i < RSE_NTXDESC; i++) {
			memset(&txq->desc[i], 0, sizeof(txq->desc[i]));
			txq->desc[i].next = htole32(pa + RSE_TXRING(q) +
			    ((i + 1) % RSE_NTXDESC) *
			    sizeof(struct rse_tx_desc));
			data = &txq->data[i];
			if (data->m == NULL)
				continue;
			bus_dmamap_unload(sc->sc_dmat, data->map);
			m_freem(data->m);
			data->m = NULL;
			ieee80211_release_node(ic, data->ni);
			data->ni = NULL;
		}
		txq->cur = txq->tail = txq->queued = 0;
	}
	sc->sc_qfull = 0;

	for (i = 0; i < RSE_NRXDESC; i++)
		rse_rx_give(sc, i);
	sc->sc_rxcur = 0;
	for (i = 0; i < RSE_NCMDDESC; i++)
		rse_cmd_give(sc, i);
	bus_dmamap_sync(sc->sc_dmat, sc->sc_rings.map, 0, sc->sc_rings.size,
	    BUS_DMASYNC_PREREAD | BUS_DMASYNC_PREWRITE);
}

static void
rse_free(struct rse_softc *sc)
{
	struct rse_rx_data *rx;
	struct rse_tx_data *tx;
	int i, q;

	for (i = 0; i < RSE_NRXDESC; i++) {
		rx = &sc->sc_rxdata[i];
		if (rx->map == NULL)
			continue;
		if (rx->m != NULL) {
			bus_dmamap_unload(sc->sc_dmat, rx->map);
			m_freem(rx->m);
			rx->m = NULL;
		}
		bus_dmamap_destroy(sc->sc_dmat, rx->map);
		rx->map = NULL;
	}
	for (q = 0; q < RSE_NTXQ; q++) {
		for (i = 0; i < RSE_NTXDESC; i++) {
			tx = &sc->sc_txq[q].data[i];
			if (tx->map == NULL)
				continue;
			if (tx->m != NULL) {
				bus_dmamap_unload(sc->sc_dmat, tx->map);
				m_freem(tx->m);
				tx->m = NULL;
			}
			bus_dmamap_destroy(sc->sc_dmat, tx->map);
			tx->map = NULL;
		}
	}
	rse_dma_free(sc, &sc->sc_fwdma);
	rse_dma_free(sc, &sc->sc_rings);
}

static int
rse_alloc(struct rse_softc *sc)
{
	struct rse_rx_data *rx;
	int i, q, error;

	error = rse_dma_alloc(sc, &sc->sc_rings, RSE_RINGS_SIZE);
	if (error != 0)
		return (error);
	error = rse_dma_alloc(sc, &sc->sc_fwdma, 0x10000);
	if (error != 0)
		goto fail;
	sc->sc_rxdesc = (struct rse_rx_desc *)(sc->sc_rings.vaddr + RSE_RXRING);
	sc->sc_cmddesc = (struct rse_rx_desc *)(sc->sc_rings.vaddr +
	    RSE_CMDRING);

	for (q = 0; q < RSE_NTXQ; q++) {
		sc->sc_txq[q].desc = (struct rse_tx_desc *)
		    (sc->sc_rings.vaddr + RSE_TXRING(q));
		/* nobody sends on the others */
		if (q > RSE_Q_VO && q != RSE_Q_MGT)
			continue;
		for (i = 0; i < RSE_NTXDESC; i++) {
			error = bus_dmamap_create(sc->sc_dmat, MCLBYTES, 1,
			    MCLBYTES, 0, BUS_DMA_NOWAIT,
			    &sc->sc_txq[q].data[i].map);
			if (error != 0) {
				sc->sc_txq[q].data[i].map = NULL;
				goto fail;
			}
		}
	}
	for (i = 0; i < RSE_NRXDESC; i++) {
		rx = &sc->sc_rxdata[i];
		error = bus_dmamap_create(sc->sc_dmat, MCLBYTES, 1, MCLBYTES,
		    0, BUS_DMA_NOWAIT, &rx->map);
		if (error != 0) {
			rx->map = NULL;
			goto fail;
		}
		rx->m = MCLGETL(NULL, M_DONTWAIT, MCLBYTES);
		if (rx->m == NULL) {
			error = ENOMEM;
			goto fail;
		}
		error = bus_dmamap_load(sc->sc_dmat, rx->map,
		    mtod(rx->m, void *), MCLBYTES, NULL,
		    BUS_DMA_NOWAIT | BUS_DMA_READ);
		if (error != 0) {
			m_freem(rx->m);
			rx->m = NULL;
			goto fail;
		}
	}
	rse_reset_rings(sc);
	return (0);
fail:
	rse_free(sc);
	return (error);
}

/*
 * Who has the registers from 0x40 on: the driver (bit 7) or the chip's own
 * power management.
 */
static int
rse_set_clock(struct rse_softc *sc, uint8_t val)
{
	int i;

	rse_write_1(sc, RSE_SYS_CLKR + 1, val);
	DELAY(400);
	if (val & 0xc0)
		return ((rse_read_1(sc, RSE_SYS_CLKR + 1) & 0x80) ==
		    (val & 0x80) ? 0 : ETIMEDOUT);
	for (i = 0; i < 100; i++) {
		if (rse_read_1(sc, RSE_SYS_CLKR + 1) & 0x40)
			return (0);
		DELAY(10);
	}
	return (ETIMEDOUT);
}

static int
rse_power_on(struct rse_softc *sc)
{
	uint16_t func;
	uint8_t reg;
	int error;

	reg = rse_read_1(sc, RSE_SYS_CLKR + 1);
	if (reg & 0x80) {
		error = rse_set_clock(sc, reg & ~0xc0);
		if (error != 0)
			return (error);
	}
	rse_write_1(sc, RSE_AFE_PLL, 0);
	DELAY(50);
	rse_write_1(sc, RSE_LDOA15, 0x34);
	DELAY(50);
	rse_write_1(sc, RSE_RPWM, 0);

	/* The MAC, its processor and the digital core in reset. */
	rse_write_1(sc, RSE_FUNC_EN + 1,
	    rse_read_1(sc, RSE_FUNC_EN + 1) & 0x73);
	DELAY(1000);
	rse_write_1(sc, RSE_CMDR, 0);
	rse_write_1(sc, RSE_TCR, 0);
	reg = rse_read_1(sc, 0x562);
	rse_write_1(sc, 0x562, reg | 0x08);
	rse_write_1(sc, 0x562, reg & ~0x08);

	/* The crystal, its bandgap and bias, the 1.5 V regulator. */
	RSE_SET_1(sc, RSE_AFE_XTAL, 0x01);
	DELAY(2000);
	RSE_CLR_1(sc, RSE_AFE_XTAL + 1, 0x04);
	RSE_SET_1(sc, RSE_AFE_MISC, 0x01);
	DELAY(1000);
	RSE_SET_1(sc, RSE_AFE_MISC, 0x02);
	DELAY(1000);
	RSE_SET_1(sc, RSE_LDOA15, 0x01);
	RSE_SET_2(sc, RSE_ISO_CTRL, 0x0800);
	RSE_SET_2(sc, RSE_FUNC_EN, RSE_FUNC_EFUSE);
	rse_write_1(sc, RSE_ISO_CTRL + 1, 0x68);

	/* The PLL, and through it the clock of the MAC. */
	DELAY(200);
	reg = rse_read_1(sc, RSE_AFE_PLL) | 0x11;
	rse_write_1(sc, RSE_AFE_PLL, reg);
	DELAY(100);
	rse_write_1(sc, RSE_AFE_PLL, reg | 0x40);
	DELAY(10);
	rse_write_1(sc, RSE_AFE_PLL, reg);
	DELAY(10);
	RSE_SET_1(sc, RSE_AFE_PLL + 1, 0x01);
	DELAY(1000);
	rse_write_1(sc, RSE_ISO_CTRL, 0xa6);
	RSE_SET_2(sc, RSE_SYS_CLKR, 0x1800);

	/* The core out of reset, and the registers from 0x40 on. */
	func = rse_read_2(sc, RSE_FUNC_EN) | RSE_FUNC_DCORE;
	rse_write_2(sc, RSE_FUNC_EN, func);
	rse_write_2(sc, RSE_FUNC_EN, func & ~RSE_FUNC_REG);
	rse_write_2(sc, RSE_FUNC_EN, func | RSE_FUNC_REG);
	RSE_CLR_2(sc, RSE_SYS_CLKR, RSE_CLK_CPU);
	reg = rse_read_1(sc, RSE_SYS_CLKR + 1);
	error = rse_set_clock(sc, (reg | 0x80) & ~0x40);
	if (error == 0)
		sc->sc_flags |= RSE_FLAG_POWERED;
	return (error);
}

static void
rse_power_off(struct rse_softc *sc)
{
	uint8_t reg;

	if (!(sc->sc_flags & RSE_FLAG_POWERED))
		return;
	sc->sc_flags &= ~RSE_FLAG_POWERED;

	RSE_SET_1(sc, RSE_LDOV12D, 0x01);
	rse_write_1(sc, RSE_SPS1_CTRL, 0);
	rse_write_1(sc, RSE_TXPAUSE, 0xff);
	rse_write_2(sc, RSE_CMDR, 0x57fc);
	DELAY(100);
	rse_write_2(sc, RSE_CMDR, 0x77fc);
	rse_write_1(sc, RSE_PHY_CCA, 0);
	DELAY(10);
	rse_write_2(sc, RSE_CMDR, 0x37fc);
	DELAY(10);
	rse_write_2(sc, RSE_CMDR, 0x77fc);
	DELAY(10);
	rse_write_2(sc, RSE_CMDR, 0x57fc);
	rse_write_2(sc, RSE_CMDR, 0);

	reg = rse_read_1(sc, RSE_SYS_CLKR + 1);
	if ((reg & 0x80) && rse_set_clock(sc, reg & ~0xc0) != 0)
		return;
	rse_write_1(sc, RSE_FUNC_EN + 1, 0xf9);
	rse_write_1(sc, RSE_SYS_CLKR + 1, 0x70);
	rse_write_1(sc, RSE_AFE_PLL + 1, 0x68);
	rse_write_1(sc, RSE_AFE_PLL, 0);
	rse_write_1(sc, RSE_LDOA15, 0x34);
	rse_write_1(sc, RSE_AFE_XTAL, 0x0e);
}

/*
 * The fuses.
 */
static int
rse_efuse_read(struct rse_softc *sc, uint16_t addr)
{
	uint32_t reg;
	int i;

	reg = rse_read_4(sc, RSE_EFUSE_CTRL);
	reg = (reg & ~0x8003ff00) | addr << 8;
	rse_write_4(sc, RSE_EFUSE_CTRL, reg);
	for (i = 0; i < 1000; i++) {
		reg = rse_read_4(sc, RSE_EFUSE_CTRL);
		if (reg & 0x80000000)
			return (reg & 0xff);
		DELAY(5);
	}
	return (-1);
}

static int
rse_read_rom(struct rse_softc *sc)
{
	uint8_t *rom = sc->sc_rom;
	uint16_t addr = 0;
	int i, off, msk, val;

	memset(rom, 0xff, sizeof(sc->sc_rom));
	if ((rse_read_1(sc, RSE_EPROM_CMD) &
	    (RSE_EPROM_93C46 | RSE_EPROM_LOADED)) != RSE_EPROM_LOADED)
		return (EIO);

	/* Blocks of 8 bytes; a head says which one and what of it follows. */
	while (addr < RSE_EFUSE_SIZE) {
		val = rse_efuse_read(sc, addr++);
		if (val == -1)
			return (ETIMEDOUT);
		if (val == 0xff)
			break;
		off = (val >> 4) * 8;
		msk = val & 0xf;
		for (i = 0; i < 8; i++) {
			if (msk & (1 << (i / 2)))
				continue;
			if (addr >= RSE_EFUSE_SIZE)
				break;
			val = rse_efuse_read(sc, addr++);
			if (val == -1)
				return (ETIMEDOUT);
			rom[off + i] = val;
		}
	}
	if ((rom[0] | rom[1] << 8) != RSE_ROM_ID)
		return (EINVAL);
	sc->sc_weak = rse_efuse_read(sc, RSE_EFUSE_CLASS) == 0xfe;
	return (0);
}

/*
 * The firmware: three pieces go through the ring for commands.
 */
static void
rse_fw_pages(struct rse_softc *sc)
{
	rse_write_4(sc, RSE_RQPN, 0xffffffff);
	rse_write_4(sc, RSE_RQPN + 4, 0xffffffff);
	rse_write_1(sc, RSE_RQPN + 8, 0xff);
	rse_write_1(sc, RSE_RQPN + 11, 0x80);
}

static int
rse_fw_wait(struct rse_softc *sc, uint8_t bits, int us)
{
	int i;

	for (i = 0; i < 2000; i++) {
		if ((rse_read_1(sc, RSE_TCR) & bits) == bits)
			return (0);
		DELAY(us);
	}
	return (ETIMEDOUT);
}

static int
rse_fw_send(struct rse_softc *sc, const void *data, size_t len, uint8_t done)
{
	struct rse_tx_ring *txq = &sc->sc_txq[RSE_Q_CMD];
	struct rse_tx_desc *d = &txq->desc[txq->cur];

	rse_fw_pages(sc);
	memcpy(sc->sc_fwdma.vaddr, data, len);
	bus_dmamap_sync(sc->sc_dmat, sc->sc_fwdma.map, 0, len,
	    BUS_DMASYNC_PREWRITE);

	d->dw1 = d->dw2 = d->dw3 = d->dw4 = d->dw5 = d->dw6 = 0;
	d->bufsize = htole32(len);
	d->bufaddr = htole32(sc->sc_fwdma.map->dm_segs[0].ds_addr);
	bus_space_barrier(sc->sc_st, sc->sc_sh, 0, sc->sc_mapsize,
	    BUS_SPACE_BARRIER_WRITE);
	d->dw0 = htole32(RSE_TXDW0_LEN(len) | RSE_TXDW0_FIRST |
	    RSE_TXDW0_LAST | RSE_TXDW0_LINIP | RSE_TXDW0_OWN);
	bus_dmamap_sync(sc->sc_dmat, sc->sc_rings.map, RSE_TXRING(RSE_Q_CMD),
	    PAGE_SIZE, BUS_DMASYNC_PREWRITE);
	txq->cur = (txq->cur + 1) % RSE_NTXDESC;
	rse_write_1(sc, RSE_TP_POLL, 1 << RSE_Q_CMD);
	return (rse_fw_wait(sc, done, 5));
}

static int
rse_load_firmware(struct rse_softc *sc)
{
	struct rse_fw_hdr hdr;
	const char *what = NULL;
	size_t imem, emem, len;
	u_char *fw;
	int error;

	error = loadfirmware(RSE_FIRMWARE, &fw, &len);
	if (error != 0) {
		printf("%s: could not read firmware %s (error %d)\n",
		    sc->sc_dev.dv_xname, RSE_FIRMWARE, error);
		return (error);
	}
	if (len < sizeof(hdr)) {
		what = "is too short";
		goto bad;
	}
	memcpy(&hdr, fw, sizeof(hdr));
	imem = letoh32(hdr.imem_size);
	emem = letoh32(hdr.emem_size);
	if (imem == 0 || emem == 0 || imem > RSE_FW_MAX || emem > RSE_FW_MAX ||
	    sizeof(hdr) + imem + emem > len) {
		what = "is not one";
		goto bad;
	}
	sc->sc_fwver = letoh16(hdr.version) & 0xff;

	error = rse_fw_send(sc, fw + sizeof(hdr), imem,
	    RSE_TCR_IMEM_DONE | RSE_TCR_IMEM_OK);
	if (error != 0) {
		what = "was not taken (first piece)";
		goto bad;
	}
	error = rse_fw_send(sc, fw + sizeof(hdr) + imem, emem,
	    RSE_TCR_EMEM_DONE | RSE_TCR_EMEM_OK);
	if (error != 0) {
		what = "was not taken (second piece)";
		goto bad;
	}

	/* Start the processor. */
	rse_fw_pages(sc);
	RSE_SET_1(sc, RSE_SYS_CLKR, RSE_CLK_CPU);
	RSE_SET_2(sc, RSE_FUNC_EN, RSE_FUNC_CPUEN);
	error = rse_fw_wait(sc, RSE_TCR_IMEM_READY, 20);
	if (error != 0) {
		what = "did not start";
		goto bad;
	}

	hdr.priv[RSE_FWPRIV_HCI] = RSE_HCI_PCIE;
	hdr.priv[RSE_FWPRIV_RF] = sc->sc_ntx << 4 | sc->sc_nrx;
	error = rse_fw_send(sc, hdr.priv, sizeof(hdr.priv), RSE_TCR_DMEM_DONE);
	if (error == 0)
		error = rse_fw_wait(sc, RSE_TCR_FWREADY, 40);
	if (error != 0) {
		what = "did not become ready";
		goto bad;
	}
	free(fw, M_DEVBUF, len);

	rse_write_4(sc, RSE_TCR, rse_read_4(sc, RSE_TCR) & ~RSE_TCR_ICV);
	rse_write_1(sc, RSE_LBKMD, 0);
	return (0);
bad:
	printf("%s: firmware %s %s (TCR 0x%x)\n", sc->sc_dev.dv_xname,
	    RSE_FIRMWARE, what, rse_read_4(sc, RSE_TCR));
	free(fw, M_DEVBUF, len);
	return (error != 0 ? error : EINVAL);
}

/* An order to the firmware: it writes 0 when it has done it. */
static void
rse_fw_cmd(struct rse_softc *sc, uint32_t cmd)
{
	int i;

	rse_write_4(sc, RSE_FWCMD, cmd);
	for (i = 0; i < 1000; i++) {
		DELAY(10);
		if (rse_read_4(sc, RSE_FWCMD) == 0)
			return;
	}
	printf("%s: firmware does not answer to 0x%08x\n",
	    sc->sc_dev.dv_xname, cmd);
}

/*
 * How strong to send, from what the maker of the card measured.
 */
static int
rse_chan_group(int chan)
{
	return (chan <= 3 ? 0 : chan <= 8 ? 1 : 2);
}

static void
rse_set_txpower(struct rse_softc *sc, int chan)
{
	static const uint16_t reg[6] = {
		0xe00, 0xe04, 0xe10, 0xe14, 0xe18, 0xe1c
	};
	static const uint8_t ofdm_diff[3] = { 0, 0x11, 1 };
	const uint8_t *rom = sc->sc_rom, *base;
	int cck, ht[2], ofdm, diff, lo = 0, hi = 0x3f, version, regulatory;
	int g = rse_chan_group(chan), pg = 0, i, j, limit, pwr, max;
	uint32_t val;

	version = rom[RSE_ROM_VERSION] | rom[RSE_ROM_VERSION + 1] << 8;
	regulatory = version >= 4 ? rom[RSE_ROM_REGULATORY] & 7 :
	    version >= 2 ? rom[RSE_ROM_REGULATORY] & 1 : 0;

	cck = rom[RSE_ROM_TXPOWER + g];
	base = &rom[RSE_ROM_TXPOWER + (sc->sc_ntx == 2 ? 12 : 6)];
	ht[0] = base[g];
	ht[1] = base[3 + g];
	ofdm = ht[0] + (rom[RSE_ROM_OFDM_DIFF +
	    (version >= 2 ? ofdm_diff[g] : 0)] & 0xf);
	if (version >= 2) {
		for (i = 0; i < 2; i++) {
			diff = (rom[RSE_ROM_HT20_DIFF + g] >> (i * 4)) & 0xf;
			ht[i] += diff < 8 ? diff : diff - 16;
		}
	}
	limit = rom[RSE_ROM_PWRGROUP + g] & 0xf;
	max = rom[RSE_ROM_PWRGROUP + 3 + g] & 0xf;

	/* The second chain is told only how much it differs. */
	diff = 0;
	if (sc->sc_ntx == 2) {
		diff = ht[1] - ht[0];
		if (regulatory == 3)
			diff += max - limit;
		diff = MIN(MAX(diff, -8), 7);
		if (diff < 0)
			lo = -diff;
		else
			hi = 0x3f - diff;
	}
	rse_bb_set(sc, RSE_BB_TXGAIN, 0x000fff00, diff & 0xf);
	rse_bb_set(sc, RSE_BB_TXAGC_CCK, 0x00007f00, MIN(cck, 0x3f));

	if (regulatory == 1 && sc->sc_npg >= 3)
		pg = g + (sc->sc_npg == 4);
	for (i = 0; i < 6; i++) {
		val = 0;
		for (j = 0; j < 4; j++) {
			pwr = (sc->sc_pg[pg][i] >> (j * 8)) & 0x7f;
			if (regulatory == 2)
				pwr = 0;
			else if (regulatory == 3)
				pwr = MIN(pwr, limit);
			pwr += i < 2 ? ofdm : ht[0];
			val |= (uint32_t)MIN(MAX(pwr, lo), hi) << (j * 8);
		}
		rse_bb_set(sc, reg[i], 0x7f7f7f7f, val);
	}
}

static void
rse_set_chan(struct rse_softc *sc, struct ieee80211_channel *c)
{
	struct ieee80211com *ic = &sc->sc_ic;
	int chan = ieee80211_chan2ieee(ic, c), i;

	if (chan < 1 || chan > 14)
		return;
	rse_set_txpower(sc, chan);

	/* 20 MHz */
	RSE_SET_1(sc, RSE_BW_OPMODE, RSE_BW_20MHZ);
	rse_bb_set(sc, RSE_BB_RFMOD, RSE_RFMOD_40MHZ, 0);
	rse_bb_set(sc, RSE_BB_RFMOD1, RSE_RFMOD_40MHZ, 0);
	if (sc->sc_cut >= 1)
		rse_write_1(sc, RSE_BB_ANAPAR2, 0x58);

	for (i = 0; i < sc->sc_nrx; i++) {
		sc->sc_chnlbw[i] = (sc->sc_chnlbw[i] & ~0xfff) |
		    RSE_CHNLBW_20MHZ | chan;
		rse_rf_write(sc, i, RSE_RF_CHNLBW, sc->sc_chnlbw[i]);
	}
	/* the radio settles; while scanning a moment has to do */
	DELAY(ic->ic_state == IEEE80211_S_SCAN ? 2000 : 10000);
}

/* What the firmware may turn by itself: nothing while scanning. */
static void
rse_set_fwmap(struct rse_softc *sc, int scanning)
{
	if (scanning) {
		sc->sc_fwmap &= ~(RSE_FWMAP_DIG | RSE_FWMAP_SS);
		rse_write_2(sc, RSE_FWMAP, sc->sc_fwmap);
		rse_write_1(sc, RSE_BB_AGC(0), 0x17);
		rse_write_1(sc, RSE_BB_AGC(1), 0x17);
		rse_write_1(sc, RSE_BB_CCA + 2, 0x40);
	} else {
		sc->sc_fwmap |= RSE_FWMAP_DIG | RSE_FWMAP_SS;
		rse_write_2(sc, RSE_FWMAP, sc->sc_fwmap);
		rse_write_1(sc, RSE_BB_CCA + 2, 0xcd);
	}
}

static void
rse_set_link(struct rse_softc *sc, uint8_t type)
{
	uint32_t tcr;

	rse_write_1(sc, RSE_MSR, (rse_read_1(sc, RSE_MSR) & ~RSE_MSR_LINK) |
	    type);
	tcr = rse_read_4(sc, RSE_TCR);
	rse_write_4(sc, RSE_TCR, tcr & ~RSE_TCR_TSFEN);
	rse_write_4(sc, RSE_TCR, tcr | RSE_TCR_TSFEN);
}

static void
rse_led(struct rse_softc *sc, int on)
{
	rse_write_1(sc, RSE_LEDCFG, (rse_read_1(sc, RSE_LEDCFG) & 0xf0) |
	    (on ? 0 : 0x08));
}

/* Which rates the access point takes; the firmware chooses among them. */
static void
rse_set_rates(struct rse_softc *sc, struct ieee80211_node *ni)
{
	static const uint8_t rate[12] = {
		2, 4, 11, 22, 12, 18, 24, 36, 48, 72, 96, 108
	};
	uint32_t map = 0;
	int i, j, band;

	for (i = 0; i < ni->ni_rates.rs_nrates; i++)
		for (j = 0; j < nitems(rate); j++)
			if ((ni->ni_rates.rs_rates[i] & IEEE80211_RATE_VAL) ==
			    rate[j])
				map |= 1 << j;
	if (sc->sc_ic.ic_curmode == IEEE80211_MODE_11B) {
		band = 0x1;
		map &= (map & 0xc) ? 0xd : 0xf;
	} else {
		band = 0x1 | 0x2;
		map &= 0xff5;
	}
	if (sc->sc_cut == 0)
		map &= ~0xf;
	if (map == 0)
		map = sc->sc_cut == 0 ? 0x10 : 0x1;
	rse_write_4(sc, RSE_RATEMASK, map);
	rse_fw_cmd(sc, RSE_FWCMD_RA_MASK | band << 8);
}

static void
rse_updateslot(struct ieee80211com *ic)
{
	struct rse_softc *sc = ic->ic_softc;

	rse_write_1(sc, RSE_SLOT, (ic->ic_flags & IEEE80211_F_SHSLOT) ?
	    IEEE80211_DUR_DS_SHSLOT : IEEE80211_DUR_DS_SLOT);
}

static void
rse_updateedca(struct ieee80211com *ic)
{
	static const uint16_t reg[EDCA_NUM_AC] = {
		RSE_EDCA_BE, RSE_EDCA_BK, RSE_EDCA_VI, RSE_EDCA_VO
	};
	struct rse_softc *sc = ic->ic_softc;
	struct ieee80211_edca_ac_params *ac;
	int aci, slot;

	slot = (ic->ic_flags & IEEE80211_F_SHSLOT) ?
	    IEEE80211_DUR_DS_SHSLOT : IEEE80211_DUR_DS_SLOT;
	for (aci = 0; aci < EDCA_NUM_AC; aci++) {
		ac = &ic->ic_edca_ac[aci];
		rse_write_4(sc, reg[aci], (uint32_t)ac->ac_txoplimit << 16 |
		    (ac->ac_ecwmax & 0xf) << 12 | (ac->ac_ecwmin & 0xf) << 8 |
		    ((ac->ac_aifsn * slot + IEEE80211_DUR_DS_SIFS) & 0xff));
	}
}

static void
rse_scan_to(void *arg)
{
	struct rse_softc *sc = arg;
	int s;

	s = splnet();
	if (sc->sc_ic.ic_state == IEEE80211_S_SCAN)
		ieee80211_next_scan(&sc->sc_ic.ic_if);
	splx(s);
}

static int
rse_newstate(struct ieee80211com *ic, enum ieee80211_state nstate, int arg)
{
	struct rse_softc *sc = ic->ic_softc;
	struct ieee80211_node *ni = ic->ic_bss;
	enum ieee80211_state ostate;
	int s, error;

	s = splnet();
	ostate = ic->ic_state;
	timeout_del(&sc->sc_scan_to);

	if (ostate == IEEE80211_S_RUN && (sc->sc_flags & RSE_FLAG_POWERED)) {
		rse_set_link(sc, 0);
		rse_write_4(sc, RSE_RCR,
		    rse_read_4(sc, RSE_RCR) & ~(RSE_RCR_CBSSID | RSE_RCR_AAP));
	}

	switch (nstate) {
	case IEEE80211_S_INIT:
		break;
	case IEEE80211_S_SCAN:
		if (ostate != IEEE80211_S_SCAN)
			rse_set_fwmap(sc, 1);
		rse_set_chan(sc, ni->ni_chan);
		timeout_add_msec(&sc->sc_scan_to, 200);
		break;
	case IEEE80211_S_AUTH:
		if (ostate == IEEE80211_S_SCAN)
			rse_set_fwmap(sc, 0);
		rse_set_chan(sc, ni->ni_chan);
		break;
	case IEEE80211_S_ASSOC:
		break;
	case IEEE80211_S_RUN:
		if (ic->ic_opmode == IEEE80211_M_MONITOR) {
			rse_set_chan(sc, ic->ic_ibss_chan);
			RSE_SET_4(sc, RSE_RCR, RSE_RCR_AAP);
			break;
		}
		rse_write_4(sc, RSE_BSSID, ni->ni_bssid[0] |
		    ni->ni_bssid[1] << 8 | ni->ni_bssid[2] << 16 |
		    (uint32_t)ni->ni_bssid[3] << 24);
		rse_write_2(sc, RSE_BSSID + 4,
		    ni->ni_bssid[4] | ni->ni_bssid[5] << 8);
		rse_write_2(sc, RSE_BCN_INTERVAL, ni->ni_intval);
		rse_write_2(sc, RSE_SIFS_OFDM, 0x0e0e);
		rse_updateslot(ic);
		rse_set_link(sc, RSE_MSR_STA);
		RSE_SET_4(sc, RSE_RCR, RSE_RCR_CBSSID);
		rse_set_rates(sc, ni);
		break;
	}

	error = sc->sc_newstate(ic, nstate, arg);
	splx(s);
	return (error);
}

/*
 * Frames.
 */
static int
rse_rssi(uint32_t rate, const uint8_t *phy)
{
	static const int8_t base[] = { 14, -2, -20, -40 };

	if (rate <= RSE_RATE_CCK11)
		return (base[phy[5] >> 6] - (phy[5] & 0x3e));
	return (((phy[4] >> 1) & 0x7f) - 110);
}

static void
rse_rx_frame(struct rse_softc *sc, int i, struct mbuf_list *ml)
{
	struct ieee80211com *ic = &sc->sc_ic;
	struct ifnet *ifp = &ic->ic_if;
	struct rse_rx_desc *d = &sc->sc_rxdesc[i];
	struct rse_rx_data *data = &sc->sc_rxdata[i];
	struct ieee80211_rxinfo rxi;
	struct ieee80211_frame *wh;
	struct ieee80211_node *ni;
	struct mbuf *m, *m1;
	uint32_t dw0 = letoh32(d->dw0), rate = RSE_RXDW3_RATE(letoh32(d->dw3));
	int len, skip, rssi = -95;

	len = RSE_RXDW0_LEN(dw0);
	skip = RSE_RXDW0_INFO(dw0) + RSE_RXDW0_SHIFT(dw0);
	if ((dw0 & (RSE_RXDW0_CRCERR | RSE_RXDW0_ICVERR)) ||
	    len < sizeof(*wh) + IEEE80211_CRC_LEN || skip + len > MCLBYTES)
		goto err;

	m1 = MCLGETL(NULL, M_DONTWAIT, MCLBYTES);
	if (m1 == NULL)
		goto err;
	bus_dmamap_sync(sc->sc_dmat, data->map, 0, MCLBYTES,
	    BUS_DMASYNC_POSTREAD);
	bus_dmamap_unload(sc->sc_dmat, data->map);
	if (bus_dmamap_load(sc->sc_dmat, data->map, mtod(m1, void *), MCLBYTES,
	    NULL, BUS_DMA_NOWAIT | BUS_DMA_READ) != 0) {
		m_freem(m1);
		if (bus_dmamap_load(sc->sc_dmat, data->map,
		    mtod(data->m, void *), MCLBYTES, NULL,
		    BUS_DMA_NOWAIT | BUS_DMA_READ) != 0)
			panic("%s: could not load old RX mbuf",
			    sc->sc_dev.dv_xname);
		goto err;
	}
	m = data->m;
	data->m = m1;
	rse_rx_give(sc, i);

	if ((dw0 & RSE_RXDW0_PHYST) && RSE_RXDW0_INFO(dw0) >= 8)
		rssi = rse_rssi(rate, mtod(m, const uint8_t *));
	m->m_pkthdr.len = m->m_len = skip + len - IEEE80211_CRC_LEN;
	m_adj(m, skip);
	wh = mtod(m, struct ieee80211_frame *);
#if NBPFILTER > 0
	if (ic->ic_rawbpf != NULL)
		bpf_mtap(ic->ic_rawbpf, m, BPF_DIRECTION_IN);
#endif
	ni = ieee80211_find_rxnode(ic, wh);
	memset(&rxi, 0, sizeof(rxi));
	rxi.rxi_rssi = rssi;
	ieee80211_inputm(ifp, m, ni, &rxi, ml);
	ieee80211_release_node(ic, ni);
	return;
err:
	ifp->if_ierrors++;
	rse_rx_give(sc, i);
}

static void
rse_rx(struct rse_softc *sc)
{
	struct mbuf_list ml = MBUF_LIST_INITIALIZER();
	int n;

	bus_dmamap_sync(sc->sc_dmat, sc->sc_rings.map, RSE_RXRING,
	    RSE_NRXDESC * sizeof(struct rse_rx_desc), BUS_DMASYNC_POSTREAD);
	for (n = 0; n < RSE_NRXDESC; n++) {
		if (letoh32(sc->sc_rxdesc[sc->sc_rxcur].dw0) & RSE_RXDW0_OWN)
			break;
		rse_rx_frame(sc, sc->sc_rxcur, &ml);
		sc->sc_rxcur = (sc->sc_rxcur + 1) % RSE_NRXDESC;
	}
	if_input(&sc->sc_ic.ic_if, &ml);
}

static void
rse_tx_done(struct rse_softc *sc, int q)
{
	struct ieee80211com *ic = &sc->sc_ic;
	struct ifnet *ifp = &ic->ic_if;
	struct rse_tx_ring *txq = &sc->sc_txq[q];
	struct rse_tx_data *data;

	bus_dmamap_sync(sc->sc_dmat, sc->sc_rings.map, RSE_TXRING(q),
	    PAGE_SIZE, BUS_DMASYNC_POSTREAD);
	while (txq->queued > 0) {
		if (letoh32(txq->desc[txq->tail].dw0) & RSE_TXDW0_OWN)
			break;
		data = &txq->data[txq->tail];
		bus_dmamap_sync(sc->sc_dmat, data->map, 0,
		    data->map->dm_mapsize, BUS_DMASYNC_POSTWRITE);
		bus_dmamap_unload(sc->sc_dmat, data->map);
		m_freem(data->m);
		data->m = NULL;
		ieee80211_release_node(ic, data->ni);
		data->ni = NULL;
		txq->tail = (txq->tail + 1) % RSE_NTXDESC;
		txq->queued--;
		sc->sc_tx_timer = 0;
	}
	if (txq->queued < RSE_NTXDESC / 2)
		sc->sc_qfull &= ~(1 << q);
	if (sc->sc_qfull == 0 && ifq_is_oactive(&ifp->if_snd)) {
		ifq_clr_oactive(&ifp->if_snd);
		(*ifp->if_start)(ifp);
	}
}

static int
rse_tx(struct rse_softc *sc, struct mbuf *m, struct ieee80211_node *ni)
{
	struct ieee80211com *ic = &sc->sc_ic;
	struct ieee80211_frame *wh = mtod(m, struct ieee80211_frame *);
	struct ieee80211_key *k;
	struct rse_tx_ring *txq;
	struct rse_tx_data *data;
	struct rse_tx_desc *d;
	uint32_t dw1, dw4, dw5;
	int type, hasqos, rate, raid, q, error;

	type = wh->i_fc[0] & IEEE80211_FC0_TYPE_MASK;
	hasqos = ieee80211_has_qos(wh);
	if (type != IEEE80211_FC0_TYPE_DATA)
		q = RSE_Q_MGT;
	else {
		q = RSE_Q_BE;
		if (hasqos) {
			switch (ieee80211_up_to_ac(ic,
			    ieee80211_get_qos(wh) & IEEE80211_QOS_TID)) {
			case EDCA_AC_BK:
				q = RSE_Q_BK;
				break;
			case EDCA_AC_VI:
				q = RSE_Q_VI;
				break;
			case EDCA_AC_VO:
				q = RSE_Q_VO;
				break;
			default:
				break;
			}
		}
	}
	txq = &sc->sc_txq[q];
	if (txq->queued >= RSE_NTXDESC - 1) {
		m_freem(m);
		return (ENOBUFS);
	}

	if (wh->i_fc[1] & IEEE80211_FC1_PROTECTED) {
		k = ieee80211_get_txkey(ic, wh, ni);
		if ((m = ieee80211_encrypt(ic, m, k)) == NULL)
			return (ENOBUFS);
		wh = mtod(m, struct ieee80211_frame *);
	}

	dw1 = RSE_TXDW1_QSEL(rse_q_sel[q]) | (hasqos ? 0 : RSE_TXDW1_NONQOS);
	dw4 = 0;
	if (type == IEEE80211_FC0_TYPE_DATA &&
	    !IEEE80211_IS_MULTICAST(wh->i_addr1)) {
		/* The firmware chooses, this is the most it may take. */
		if (ic->ic_curmode == IEEE80211_MODE_11B) {
			raid = RSE_RAID_B;
			rate = RSE_RATE_CCK11;
		} else {
			raid = RSE_RAID_BG;
			rate = RSE_RATE_OFDM54;
		}
		if (m->m_pkthdr.len + IEEE80211_CRC_LEN > ic->ic_rtsthreshold)
			dw4 |= RSE_TXDW4_RTS;
		else if ((ic->ic_flags & IEEE80211_F_USEPROT) &&
		    ic->ic_curmode != IEEE80211_MODE_11B)
			dw4 |= ic->ic_protmode == IEEE80211_PROT_RTSCTS ?
			    RSE_TXDW4_RTS : RSE_TXDW4_CTS;
		if (dw4 != 0 && ic->ic_curmode != IEEE80211_MODE_11B &&
		    !(ic->ic_flags & IEEE80211_F_USEPROT))
			dw4 |= RSE_TXDW4_RTSRATE(RSE_RATE_OFDM24);
	} else {
		raid = RSE_RAID_FIXED;
		rate = RSE_RATE_CCK1;
		dw4 |= RSE_TXDW4_USERRATE;
	}
	if (sc->sc_cut == 0 && rate <= RSE_RATE_CCK11)
		rate = RSE_RATE_OFDM6 + 2;	/* the first chips cannot */
	dw4 |= RSE_TXDW4_RAID(raid);
	dw5 = RSE_TXDW5_RATE(rate) | RSE_TXDW5_FALLBACK;

	data = &txq->data[txq->cur];
	error = bus_dmamap_load_mbuf(sc->sc_dmat, data->map, m,
	    BUS_DMA_NOWAIT | BUS_DMA_WRITE);
	if (error == EFBIG && m_defrag(m, M_DONTWAIT) == 0)
		error = bus_dmamap_load_mbuf(sc->sc_dmat, data->map, m,
		    BUS_DMA_NOWAIT | BUS_DMA_WRITE);
	if (error != 0) {
		m_freem(m);
		return (error);
	}
	bus_dmamap_sync(sc->sc_dmat, data->map, 0, data->map->dm_mapsize,
	    BUS_DMASYNC_PREWRITE);
	data->m = m;
	data->ni = ni;
	wh = mtod(m, struct ieee80211_frame *);	/* m_defrag() moves it */

	d = &txq->desc[txq->cur];
	d->dw1 = htole32(dw1);
	d->dw2 = 0;
	d->dw3 = htole32(RSE_TXDW3_SEQ(letoh16(*(uint16_t *)wh->i_seq) >>
	    IEEE80211_SEQ_SEQ_SHIFT));
	d->dw4 = htole32(dw4);
	d->dw5 = htole32(dw5);
	d->dw6 = 0;
	d->bufsize = htole32(m->m_pkthdr.len);
	d->bufaddr = htole32(data->map->dm_segs[0].ds_addr);
	bus_space_barrier(sc->sc_st, sc->sc_sh, 0, sc->sc_mapsize,
	    BUS_SPACE_BARRIER_WRITE);
	d->dw0 = htole32(RSE_TXDW0_LEN(m->m_pkthdr.len) |
	    RSE_TXDW0_OFFSET(32) | RSE_TXDW0_FIRST | RSE_TXDW0_LAST |
	    RSE_TXDW0_OWN);
	bus_dmamap_sync(sc->sc_dmat, sc->sc_rings.map, RSE_TXRING(q),
	    PAGE_SIZE, BUS_DMASYNC_PREWRITE);

	txq->cur = (txq->cur + 1) % RSE_NTXDESC;
	if (++txq->queued >= RSE_NTXDESC - 2)
		sc->sc_qfull |= 1 << q;
	rse_write_2(sc, RSE_TP_POLL, 1 << q);
	return (0);
}

static void
rse_start(struct ifnet *ifp)
{
	struct rse_softc *sc = ifp->if_softc;
	struct ieee80211com *ic = &sc->sc_ic;
	struct ieee80211_node *ni;
	struct mbuf *m;

	if (!(ifp->if_flags & IFF_RUNNING) || ifq_is_oactive(&ifp->if_snd))
		return;

	for (;;) {
		if (sc->sc_qfull != 0) {
			ifq_set_oactive(&ifp->if_snd);
			break;
		}
		m = mq_dequeue(&ic->ic_mgtq);
		if (m != NULL) {
			ni = m->m_pkthdr.ph_cookie;
			goto sendit;
		}
		if (ic->ic_state != IEEE80211_S_RUN)
			break;
		m = ifq_dequeue(&ifp->if_snd);
		if (m == NULL)
			break;
#if NBPFILTER > 0
		if (ifp->if_bpf != NULL)
			bpf_mtap(ifp->if_bpf, m, BPF_DIRECTION_OUT);
#endif
		if ((m = ieee80211_encap(ifp, m, &ni)) == NULL)
			continue;
sendit:
#if NBPFILTER > 0
		if (ic->ic_rawbpf != NULL)
			bpf_mtap(ic->ic_rawbpf, m, BPF_DIRECTION_OUT);
#endif
		if (rse_tx(sc, m, ni) != 0) {
			ieee80211_release_node(ic, ni);
			ifp->if_oerrors++;
			continue;
		}
		sc->sc_tx_timer = 5;
		ifp->if_timer = 1;
	}
}

static int
rse_intr(void *arg)
{
	struct rse_softc *sc = arg;
	uint32_t status;
	int i, q;

	if (!(sc->sc_flags & RSE_FLAG_POWERED))
		return (0);
	status = rse_read_4(sc, RSE_ISR);
	if (status == 0 || status == 0xffffffff)
		return (0);
	rse_write_4(sc, RSE_IMR, 0);
	rse_write_4(sc, RSE_ISR, status);

	if (sc->sc_ic.ic_if.if_flags & IFF_RUNNING) {
		if (status & (RSE_INT_ROK | RSE_INT_RDU | RSE_INT_RXFOVW))
			rse_rx(sc);
		for (q = 0; q < RSE_NTXQ; q++)
			if (q != RSE_Q_CMD && (status & RSE_INT_TX(q)))
				rse_tx_done(sc, q);
		/* what the firmware tells: nothing we would need */
		if (status & RSE_INT_RXCMD)
			for (i = 0; i < RSE_NCMDDESC; i++)
				if (!(letoh32(sc->sc_cmddesc[i].dw0) &
				    RSE_RXDW0_OWN))
					rse_cmd_give(sc, i);
		rse_write_4(sc, RSE_IMR, RSE_INTRS);
	}
	return (1);
}

/*
 * Start and stop.
 */
static void
rse_mac_init(struct rse_softc *sc)
{
	int i;

	rse_write_2(sc, RSE_CMDR, 0x37fc);
	RSE_SET_4(sc, RSE_TCR, RSE_TCR_PRE2FULL);
	rse_write_4(sc, RSE_RCR, RSE_RCR_APPFCS | RSE_RCR_APWRMGT |
	    RSE_RCR_AMF | RSE_RCR_ADF | RSE_RCR_APP_MIC | RSE_RCR_APP_ICV |
	    RSE_RCR_AB | RSE_RCR_AM | RSE_RCR_APM | RSE_RCR_PHYST |
	    RSE_RCR_FIFO7);

	/* Times, in microseconds. */
	rse_write_2(sc, RSE_SIFS_CCK, 0x0a0a);
	rse_write_2(sc, RSE_SIFS_OFDM, 0x1010);
	rse_write_1(sc, RSE_ACK_TIMEOUT, 0x40);
	rse_write_2(sc, RSE_BCN_INTERVAL, 100);
	rse_write_2(sc, RSE_ATIMWND, 2);
	RSE_SET_1(sc, RSE_RXDMA, 0x40);

	/* The rates for answers, and what follows on a lost frame. */
	rse_write_1(sc, RSE_RRSR, sc->sc_cut == 0 ? 0xf0 : 0xff);
	rse_write_1(sc, RSE_RRSR + 1, 0x01);
	rse_write_1(sc, RSE_RRSR + 2, 0x00);
	if (sc->sc_cut == 0)
		for (i = 0; i < 8; i++)
			rse_write_4(sc, RSE_ARFR + i * 4, 0x1f0ff0f0);
	rse_write_1(sc, RSE_AGGLEN_H, 0x0f);
	rse_write_2(sc, RSE_AGGLEN_L, 0x7442);
	rse_write_2(sc, RSE_AGGLEN_L + 2, 0xddd7);
	rse_write_2(sc, RSE_AGGLEN_L + 4, 0xd772);
	rse_write_2(sc, RSE_AGGLEN_L + 6, 0xfffd);
	rse_write_4(sc, RSE_DARFRC, 0x04010000);
	rse_write_4(sc, RSE_DARFRC + 4, 0x09070605);
	rse_write_4(sc, RSE_RARFRC, 0x04010000);
	rse_write_4(sc, RSE_RARFRC + 4, 0x09070605);
	rse_write_2(sc, RSE_SG_RATE, 0xffff);
	rse_write_2(sc, RSE_NAV_PROT, 0x0080);
	rse_write_1(sc, RSE_CFEND_TH, 0xff);
	rse_write_1(sc, RSE_AMPDU_SPACE, 0x07);
	rse_write_1(sc, RSE_TXOP_STALL, 0);
	/* 32 bytes on the signal in front of every frame */
	rse_write_1(sc, RSE_RXDRVINFO, 4);
	RSE_CLR_1(sc, RSE_ISO_CTRL + 1, 0x01);
	rse_write_1(sc, RSE_EFUSE_CTRL + 3, 0x72);

	for (i = 0; i < nitems(rse_mac_tab); i++)
		rse_write_1(sc, rse_mac_tab[i][0], rse_mac_tab[i][1]);
	rse_write_4(sc, RSE_RCR,
	    rse_read_4(sc, RSE_RCR) & ~(RSE_RCR_ACRC32 | RSE_RCR_AICV));
	rse_write_2(sc, RSE_CMDR, 0x37fc);
}

static void
rse_bb_init(struct rse_softc *sc)
{
	static const uint16_t pgreg[7] = {
		0xe00, 0xe04, 0xe10, 0xe14, 0xe18, 0xe1c, 0xe08
	};
	const uint32_t (*tab)[3] = NULL;
	int i, j, n = 0;

	for (i = 0; i < nitems(rse_bb_tab); i++) {
		rse_write_4(sc, rse_bb_tab[i][0], rse_bb_tab[i][1]);
		DELAY(1);
	}
	if (sc->sc_ntx == 1 && sc->sc_nrx == 1) {
		tab = rse_bb_1t1r_tab;
		n = nitems(rse_bb_1t1r_tab);
	} else if (sc->sc_ntx == 1) {
		tab = rse_bb_1t2r_tab;
		n = nitems(rse_bb_1t2r_tab);
	}
	for (i = 0; i < n; i++)
		rse_bb_set(sc, tab[i][0], tab[i][1], tab[i][2]);

	sc->sc_npg = 0;
	for (i = 0; i < nitems(rse_pg_tab); i++) {
		for (j = 0; j < nitems(pgreg); j++)
			if (pgreg[j] == rse_pg_tab[i][0])
				break;
		if (j == nitems(pgreg) || sc->sc_npg == nitems(sc->sc_pg))
			continue;
		sc->sc_pg[sc->sc_npg][j] = rse_pg_tab[i][2];
		if (j == 5)
			sc->sc_npg++;
	}

	for (i = 0; i < nitems(rse_agc_tab); i++) {
		rse_write_4(sc, RSE_AGC_REG, rse_agc_tab[i]);
		DELAY(1);
	}
}

static void
rse_rf_init(struct rse_softc *sc)
{
	uint32_t env, bit;
	int i, p;

	rse_write_1(sc, RSE_AFE_XTAL + 1, 0xdb);
	if (sc->sc_cut == 0)
		rse_write_1(sc, RSE_SPS1_CTRL + 3, 0x07);
	else
		rse_write_1(sc, RSE_RF_CTRL, 0x07);

	for (p = 0; p < sc->sc_nrx; p++) {
		/* The wires to the radio are ours for as long. */
		bit = p == 0 ? 0x00000010 : 0x00100000;
		env = rse_read_4(sc, RSE_BB_RFENV_SW) & bit;
		RSE_SET_4(sc, RSE_BB_RFENV_OE(p), 0x00100000);
		RSE_SET_4(sc, RSE_BB_RFENV_OE(p), 0x00000010);
		rse_bb_set(sc, RSE_BB_HSSI2(p), 0x400, 0);
		rse_bb_set(sc, RSE_BB_HSSI2(p), 0x800, 0);

		if (p == 0) {
			for (i = 0; i < nitems(rse_rfa_tab); i++)
				if (!rse_tab_pause(rse_rfa_tab[i][0]))
					rse_rf_write(sc, 0, rse_rfa_tab[i][0],
					    rse_rfa_tab[i][1]);
			if (sc->sc_weak) {
				i = rse_rf_read(sc, 0, RSE_RF_IPA);
				rse_rf_write(sc, 0, RSE_RF_IPA,
				    (i & ~0xf) | ((i + 1) & 0xf));
			}
		} else {
			for (i = 0; i < nitems(rse_rfb_tab); i++)
				if (!rse_tab_pause(rse_rfb_tab[i][0]))
					rse_rf_write(sc, 1, rse_rfb_tab[i][0],
					    rse_rfb_tab[i][1]);
		}
		rse_write_4(sc, RSE_BB_RFENV_SW,
		    (rse_read_4(sc, RSE_BB_RFENV_SW) & ~bit) | env);
	}
	for (p = 0; p < sc->sc_nrx; p++)
		sc->sc_chnlbw[p] = rse_rf_read(sc, p, RSE_RF_CHNLBW);
}

/* Settings of the PCI Express side, one after the other. */
static void
rse_ephy_init(struct rse_softc *sc)
{
	static const struct { uint16_t val; uint8_t cmd; } set[] = {
		{ 0x1000, 0x20 }, { 0xa0eb, 0x3e }, { 0xff80, 0x39 }
	};
	int i, n;

	rse_write_4(sc, 0x540, 0x73c11);
	rse_write_4(sc, 0x548, 0x2407c);
	for (i = 0; i < nitems(set); i++) {
		rse_write_2(sc, 0x550, set[i].val);
		rse_write_1(sc, 0x554, set[i].cmd);
		for (n = 0; n < 100; n++) {
			if (!(rse_read_1(sc, 0x554) & 0x20))
				break;
			DELAY(50);
		}
	}
	rse_write_1(sc, 0x560, 0);
}

int
rse_init(struct ifnet *ifp)
{
	struct rse_softc *sc = ifp->if_softc;
	struct ieee80211com *ic = &sc->sc_ic;
	bus_addr_t pa = sc->sc_rings.map->dm_segs[0].ds_addr;
	int i, error;

	rse_reset_rings(sc);

	error = rse_power_on(sc);
	if (error != 0) {
		printf("%s: could not power on adapter\n",
		    sc->sc_dev.dv_xname);
		goto fail;
	}
	rse_write_4(sc, RSE_IMR, 0);
	rse_write_2(sc, RSE_CMDR, 0x07fc);

	/* Without these the chip does not take its firmware. */
	rse_write_1(sc, 0x006, 0x30);
	rse_write_1(sc, 0x049, 0xf0);
	rse_write_1(sc, 0x04b, 0x81);
	rse_write_1(sc, 0x0b5, 0x21);
	rse_write_4(sc, RSE_TXDESC_MSK, 0xffffffff);
	rse_write_1(sc, 0x11a, 0);
	rse_write_1(sc, 0x11b, 0);
	for (i = 0; i < 32; i++)
		rse_write_1(sc, RSE_INIMCS + i, 0x1b);
	rse_write_1(sc, RSE_CFEND_TH, 0xff);
	rse_write_1(sc, 0x503, 0x22);
	rse_write_1(sc, 0x560, 0);
	rse_write_1(sc, RSE_DBG_PORT, 0x91);

	/* Where the rings are. */
	rse_write_4(sc, RSE_RX_BASE, pa + RSE_RXRING);
	rse_write_4(sc, RSE_RXCMD_BASE, pa + RSE_CMDRING);
	for (i = 0; i < RSE_NTXQ; i++)
		rse_write_4(sc, rse_q_base[i], pa + RSE_TXRING(i));
	rse_write_2(sc, RSE_CMDR, 0x37fc);

	for (i = 0; i < 20; i++) {
		if ((rse_read_1(sc, RSE_TCR) & RSE_TCR_TXDMA_INIT) ==
		    RSE_TCR_TXDMA_INIT)
			break;
		DELAY(5);
	}
	if (i == 20) {
		RSE_CLR_1(sc, RSE_CMDR, RSE_CMDR_TXDMA);
		DELAY(2);
		RSE_SET_1(sc, RSE_CMDR, RSE_CMDR_TXDMA);
	}
	sc->sc_cut = (rse_read_4(sc, RSE_PMC_FSM) >> 16) & 0xf;

	/* The switch that turns the radio off: respect it. */
	rse_write_1(sc, RSE_PINMUX, RSE_PINMUX_EN);
	RSE_CLR_1(sc, RSE_GPIO_IO_SEL, RSE_GPIO_RADIO);
	DELAY(10000);
	if (!(rse_read_1(sc, RSE_GPIO_IN) & RSE_GPIO_RADIO)) {
		printf("%s: radio is disabled by hardware switch\n",
		    sc->sc_dev.dv_xname);
		error = EPERM;
		goto fail;
	}

	error = rse_load_firmware(sc);
	if (error != 0)
		goto fail;
	rse_mac_init(sc);
	sc->sc_fwmap = rse_read_2(sc, RSE_FWMAP);
	rse_bb_init(sc);
	rse_rf_init(sc);
	rse_bb_set(sc, RSE_BB_RFMOD, RSE_RFMOD_CCK, 1);
	rse_bb_set(sc, RSE_BB_RFMOD, RSE_RFMOD_OFDM, 1);

	rse_write_4(sc, RSE_INIRTSMCS,
	    0x000fff << 8 | rse_read_1(sc, RSE_INIRTSMCS));
	rse_write_1(sc, RSE_BW_OPMODE, RSE_BW_20MHZ);
	rse_write_2(sc, RSE_RETRY_LIMIT, 0x3030);
	rse_write_1(sc, RSE_MLT, 0x8f);
	rse_write_1(sc, RSE_AMPDU_SPACE, sc->sc_ntx == 1 ? 0x50 : 0x98);

	IEEE80211_ADDR_COPY(ic->ic_myaddr, LLADDR(ifp->if_sadl));
	for (i = 0; i < IEEE80211_ADDR_LEN; i++)
		rse_write_1(sc, RSE_MACID + i, ic->ic_myaddr[i]);
	RSE_CLR_1(sc, RSE_PINMUX, RSE_PINMUX_EN);
	rse_write_1(sc, 0x04d, 0);

	if (sc->sc_fwver >= 0x49) {
		rse_write_1(sc, RSE_FW_RSVD_PG,
		    (rse_read_1(sc, RSE_FW_RSVD_PG) & ~0x10) | 0x20);
		rse_write_4(sc, RSE_TXDESC_MSK, 0xffffcfff);
	}
	if (sc->sc_fwver >= 0x35) {
		rse_write_2(sc, RSE_FWMAP, sc->sc_fwmap | RSE_FWMAP_RA_INIT);
		DELAY(1000);
	} else
		rse_fw_cmd(sc, RSE_FWCMD_RA_INIT);
	rse_ephy_init(sc);

	rse_write_1(sc, RSE_SECR, 0);	/* net80211 does it */
	rse_write_4(sc, RSE_EDCA_BE, 0x5e4322);
	rse_write_4(sc, RSE_EDCA_BK, 0x5e4322);
	rse_write_4(sc, RSE_EDCA_VI, 0x5e4322);
	rse_write_4(sc, RSE_EDCA_VO, 0x5e4322);
	if (sc->sc_ntx == 1 && sc->sc_nrx == 2) {
		/* receive with both antennas */
		rse_bb_set(sc, RSE_BB_RXPATH, 0x000000ff, 0x33);
		rse_bb_set(sc, RSE_BB_RXPATH1, 0x0000000f, 0x3);
		rse_bb_set(sc, RSE_BB_RXPATH, 0x00000400, 1);
	}
	rse_write_1(sc, RSE_TXPAUSE, 0);
	rse_set_link(sc, 0);
	rse_led(sc, 1);

	ic->ic_bss->ni_chan = ic->ic_ibss_chan;
	rse_set_chan(sc, ic->ic_ibss_chan);

	ifq_clr_oactive(&ifp->if_snd);
	ifp->if_flags |= IFF_RUNNING;
	rse_write_4(sc, RSE_ISR, rse_read_4(sc, RSE_ISR));
	rse_write_4(sc, RSE_IMR, RSE_INTRS);
	rse_write_4(sc, RSE_IMR + 4, 0);

	if (ic->ic_opmode == IEEE80211_M_MONITOR)
		ieee80211_new_state(ic, IEEE80211_S_RUN, -1);
	else
		ieee80211_new_state(ic, IEEE80211_S_SCAN, -1);
	return (0);
fail:
	rse_stop(ifp);
	return (error);
}

void
rse_stop(struct ifnet *ifp)
{
	struct rse_softc *sc = ifp->if_softc;
	struct ieee80211com *ic = &sc->sc_ic;
	int s;

	s = splnet();
	sc->sc_tx_timer = 0;
	ifp->if_timer = 0;
	ifp->if_flags &= ~IFF_RUNNING;
	ifq_clr_oactive(&ifp->if_snd);

	ieee80211_new_state(ic, IEEE80211_S_INIT, -1);
	timeout_del(&sc->sc_scan_to);
	task_del(systq, &sc->sc_init_task);

	if (sc->sc_flags & RSE_FLAG_POWERED) {
		rse_write_4(sc, RSE_IMR, 0);
		rse_led(sc, 0);
		rse_power_off(sc);
	}
	rse_reset_rings(sc);
	splx(s);
}

static void
rse_init_task(void *arg)
{
	struct rse_softc *sc = arg;
	struct ifnet *ifp = &sc->sc_ic.ic_if;
	int s;

	s = splnet();
	while (sc->sc_flags & RSE_FLAG_BUSY)
		tsleep_nsec(&sc->sc_flags, 0, "rsepwr", INFSLP);
	sc->sc_flags |= RSE_FLAG_BUSY;

	if (ifp->if_flags & IFF_RUNNING)
		rse_stop(ifp);
	if ((ifp->if_flags & (IFF_UP | IFF_RUNNING)) == IFF_UP)
		rse_init(ifp);

	sc->sc_flags &= ~RSE_FLAG_BUSY;
	wakeup(&sc->sc_flags);
	splx(s);
}

static void
rse_watchdog(struct ifnet *ifp)
{
	struct rse_softc *sc = ifp->if_softc;

	ifp->if_timer = 0;
	if (sc->sc_tx_timer > 0) {
		if (--sc->sc_tx_timer == 0) {
			printf("%s: device timeout\n", sc->sc_dev.dv_xname);
			task_add(systq, &sc->sc_init_task);
			ifp->if_oerrors++;
			return;
		}
		ifp->if_timer = 1;
	}
	ieee80211_watchdog(ifp);
}

static int
rse_ioctl(struct ifnet *ifp, u_long cmd, caddr_t data)
{
	struct rse_softc *sc = ifp->if_softc;
	struct ieee80211com *ic = &sc->sc_ic;
	int s, error = 0;

	s = splnet();
	/* rse_init() sleeps: one at a time. */
	while ((sc->sc_flags & RSE_FLAG_BUSY) && error == 0)
		error = tsleep_nsec(&sc->sc_flags, PCATCH, "rseioc", INFSLP);
	if (error != 0) {
		splx(s);
		return (error);
	}
	sc->sc_flags |= RSE_FLAG_BUSY;

	switch (cmd) {
	case SIOCSIFADDR:
		ifp->if_flags |= IFF_UP;
		/* FALLTHROUGH */
	case SIOCSIFFLAGS:
		if (ifp->if_flags & IFF_UP) {
			if (!(ifp->if_flags & IFF_RUNNING))
				error = rse_init(ifp);
		} else if (ifp->if_flags & IFF_RUNNING)
			rse_stop(ifp);
		break;
	case SIOCS80211CHANNEL:
		error = ieee80211_ioctl(ifp, cmd, data);
		if (error == ENETRESET &&
		    ic->ic_opmode == IEEE80211_M_MONITOR) {
			if (ifp->if_flags & IFF_RUNNING)
				rse_set_chan(sc, ic->ic_ibss_chan);
			error = 0;
		}
		break;
	default:
		error = ieee80211_ioctl(ifp, cmd, data);
	}

	if (error == ENETRESET) {
		error = 0;
		if ((ifp->if_flags & (IFF_UP | IFF_RUNNING)) ==
		    (IFF_UP | IFF_RUNNING)) {
			rse_stop(ifp);
			error = rse_init(ifp);
		}
	}
	sc->sc_flags &= ~RSE_FLAG_BUSY;
	wakeup(&sc->sc_flags);
	splx(s);
	return (error);
}

static int
rse_media_change(struct ifnet *ifp)
{
	int error;

	error = ieee80211_media_change(ifp);
	if (error != ENETRESET)
		return (error);
	if ((ifp->if_flags & (IFF_UP | IFF_RUNNING)) ==
	    (IFF_UP | IFF_RUNNING)) {
		rse_stop(ifp);
		error = rse_init(ifp);
	}
	return (error);
}

static const struct pci_matchid rse_devices[] = {
	{ PCI_VENDOR_REALTEK, 0x8171 },
	{ PCI_VENDOR_REALTEK, 0x8172 },
	{ PCI_VENDOR_REALTEK, 0x8173 },
	{ PCI_VENDOR_REALTEK, 0x8174 },
};

int
rse_match(struct device *parent, void *match, void *aux)
{
	struct pci_attach_args *pa = aux;

	/* The older RTL8192E has this number too, another revision. */
	if (PCI_VENDOR(pa->pa_id) == PCI_VENDOR_REALTEK &&
	    PCI_PRODUCT(pa->pa_id) == PCI_PRODUCT_REALTEK_RTL8192E)
		return (PCI_REVISION(pa->pa_class) == 0x10);
	return (pci_matchbyid(pa, rse_devices, nitems(rse_devices)));
}

void
rse_attach(struct device *parent, struct device *self, void *aux)
{
	struct rse_softc *sc = (struct rse_softc *)self;
	struct pci_attach_args *pa = aux;
	struct ieee80211com *ic = &sc->sc_ic;
	struct ifnet *ifp = &ic->ic_if;
	pci_intr_handle_t ih;
	const char *intrstr;
	pcireg_t reg, memtype;
	int i, bar, off, error;

	sc->sc_dmat = pa->pa_dmat;
	sc->sc_pc = pa->pa_pc;
	sc->sc_tag = pa->pa_tag;
	timeout_set(&sc->sc_scan_to, rse_scan_to, sc);
	task_set(&sc->sc_init_task, rse_init_task, sc);

	pci_set_powerstate(pa->pa_pc, pa->pa_tag, PCI_PMCSR_STATE_D0);

	/* The first of its regions that is memory, usually the second. */
	for (bar = PCI_MAPREG_START; bar < PCI_MAPREG_END; bar += 4) {
		if (!pci_mapreg_probe(pa->pa_pc, pa->pa_tag, bar, &memtype) ||
		    PCI_MAPREG_TYPE(memtype) != PCI_MAPREG_TYPE_MEM)
			continue;
		break;
	}
	if (bar == PCI_MAPREG_END || pci_mapreg_map(pa, bar, memtype, 0,
	    &sc->sc_st, &sc->sc_sh, NULL, &sc->sc_mapsize, 0) != 0) {
		printf(": can't map mem space\n");
		return;
	}
	if (sc->sc_mapsize < 0x1000) {
		printf(": mem space too small\n");
		goto unmap;
	}
	if (pci_intr_map_msi(pa, &ih) && pci_intr_map(pa, &ih)) {
		printf(": can't map interrupt\n");
		goto unmap;
	}
	intrstr = pci_intr_string(sc->sc_pc, ih);
	sc->sc_ih = pci_intr_establish(sc->sc_pc, ih, IPL_NET, rse_intr, sc,
	    sc->sc_dev.dv_xname);
	if (sc->sc_ih == NULL) {
		printf(": can't establish interrupt");
		if (intrstr != NULL)
			printf(" at %s", intrstr);
		printf("\n");
		goto unmap;
	}
	printf(": %s\n", intrstr);

	/* The link must not doze off: the chip loses its place then. */
	if (pci_get_capability(sc->sc_pc, sc->sc_tag, PCI_CAP_PCIEXPRESS,
	    &off, NULL)) {
		reg = pci_conf_read(sc->sc_pc, sc->sc_tag,
		    off + PCI_PCIE_LCSR);
		reg &= ~(PCI_PCIE_LCSR_ASPM_L0S | PCI_PCIE_LCSR_ASPM_L1);
		pci_conf_write(sc->sc_pc, sc->sc_tag, off + PCI_PCIE_LCSR,
		    reg);
	}

	/* The fuses can be read as the firmware left the chip; or else after
	 * it has been powered on. */
	error = rse_read_rom(sc);
	if (error != 0) {
		error = rse_power_on(sc);
		if (error == 0)
			error = rse_read_rom(sc);
		rse_power_off(sc);
	}
	if (error != 0) {
		printf("%s: cannot be started: error %d\n",
		    sc->sc_dev.dv_xname, error);
		goto unintr;
	}
	IEEE80211_ADDR_COPY(ic->ic_myaddr, &sc->sc_rom[RSE_ROM_MACADDR]);
	switch (sc->sc_rom[RSE_ROM_BOARD]) {
	case 0:
		sc->sc_ntx = sc->sc_nrx = 2;
		break;
	case 3:
		sc->sc_ntx = sc->sc_nrx = 1;
		break;
	default:
		sc->sc_ntx = 1;
		sc->sc_nrx = 2;
		break;
	}

	error = rse_alloc(sc);
	if (error != 0) {
		printf("%s: could not allocate buffers\n",
		    sc->sc_dev.dv_xname);
		goto unintr;
	}
	printf("%s: RTL%s, %dT%dR, address %s\n", sc->sc_dev.dv_xname,
	    sc->sc_ntx == 2 ? "8192SE" : "8191SE", sc->sc_ntx, sc->sc_nrx,
	    ether_sprintf(ic->ic_myaddr));

	ic->ic_phytype = IEEE80211_T_OFDM;
	ic->ic_opmode = IEEE80211_M_STA;
	ic->ic_state = IEEE80211_S_INIT;
	ic->ic_caps = IEEE80211_C_MONITOR | IEEE80211_C_SHPREAMBLE |
	    IEEE80211_C_SHSLOT | IEEE80211_C_WEP | IEEE80211_C_RSN;
	ic->ic_sup_rates[IEEE80211_MODE_11B] = ieee80211_std_rateset_11b;
	ic->ic_sup_rates[IEEE80211_MODE_11G] = ieee80211_std_rateset_11g;
	for (i = 1; i <= 14; i++) {
		ic->ic_channels[i].ic_freq =
		    ieee80211_ieee2mhz(i, IEEE80211_CHAN_2GHZ);
		ic->ic_channels[i].ic_flags = IEEE80211_CHAN_CCK |
		    IEEE80211_CHAN_OFDM | IEEE80211_CHAN_DYN |
		    IEEE80211_CHAN_2GHZ;
	}

	ifp->if_softc = sc;
	ifp->if_flags = IFF_BROADCAST | IFF_SIMPLEX | IFF_MULTICAST;
	ifp->if_ioctl = rse_ioctl;
	ifp->if_start = rse_start;
	ifp->if_watchdog = rse_watchdog;
	memcpy(ifp->if_xname, sc->sc_dev.dv_xname, IFNAMSIZ);

	if_attach(ifp);
	ieee80211_ifattach(ifp);
	ic->ic_updateslot = rse_updateslot;
	ic->ic_updateedca = rse_updateedca;
	sc->sc_newstate = ic->ic_newstate;
	ic->ic_newstate = rse_newstate;
	ieee80211_media_init(ifp, rse_media_change, ieee80211_media_status);
	sc->sc_flags |= RSE_FLAG_ATTACHED;
	return;

unintr:
	pci_intr_disestablish(sc->sc_pc, sc->sc_ih);
	sc->sc_ih = NULL;
unmap:
	bus_space_unmap(sc->sc_st, sc->sc_sh, sc->sc_mapsize);
	sc->sc_mapsize = 0;
}

int
rse_detach(struct device *self, int flags)
{
	struct rse_softc *sc = (struct rse_softc *)self;
	struct ifnet *ifp = &sc->sc_ic.ic_if;
	int s;

	s = splnet();
	if (sc->sc_flags & RSE_FLAG_ATTACHED) {
		if (ifp->if_flags & IFF_RUNNING)
			rse_stop(ifp);
		task_del(systq, &sc->sc_init_task);
		timeout_del(&sc->sc_scan_to);
		ieee80211_ifdetach(ifp);
		if_detach(ifp);
		sc->sc_flags &= ~RSE_FLAG_ATTACHED;
		rse_free(sc);
	}
	if (sc->sc_ih != NULL)
		pci_intr_disestablish(sc->sc_pc, sc->sc_ih);
	sc->sc_ih = NULL;
	if (sc->sc_mapsize != 0)
		bus_space_unmap(sc->sc_st, sc->sc_sh, sc->sc_mapsize);
	sc->sc_mapsize = 0;
	splx(s);
	return (0);
}

int
rse_activate(struct device *self, int act)
{
	struct rse_softc *sc = (struct rse_softc *)self;
	struct ifnet *ifp = &sc->sc_ic.ic_if;

	if (!(sc->sc_flags & RSE_FLAG_ATTACHED))
		return (0);
	switch (act) {
	case DVACT_QUIESCE:
		if (ifp->if_flags & IFF_RUNNING)
			rse_stop(ifp);
		break;
	case DVACT_WAKEUP:
		rse_init_task(sc);
		break;
	}
	return (0);
}
