/*
 * Broadcom's backplane as brcmsmac asks for it: the cores of a wireless
 * card, and the few things the card's own memory says about it. The names are
 * those of Linux; what is behind them is in own/brcmsmac and is ours.
 */
#ifndef _LINUX_BCMA_H
#define _LINUX_BCMA_H

#include <linux/types.h>
#include <linux/io.h>
#include <linux/device.h>
#include <linux/pci.h>
#include <linux/pci_ids.h>

#define BCMA_MANUF_ARM			0x43b
#define BCMA_MANUF_BCM			0x4bf
#define BCMA_CORE_OOB_ROUTER		0x367
#define BCMA_CORE_CHIPCOMMON		0x800
#define BCMA_CORE_80211			0x812
#define BCMA_CORE_PCIE			0x820
#define BCMA_CORE_SDIO_DEV		0x829
#define BCMA_CORE_I2S			0x834
#define BCMA_CORE_DEFAULT		0xfff

#define BCMA_CHIP_ID_BCM4313		0x4313
#define BCMA_CHIP_ID_BCM43224		43224
#define BCMA_CHIP_ID_BCM43225		43225
/* (these are in routers, and only named) */
#define BCMA_CHIP_ID_BCM4716		0x4716
#define BCMA_CHIP_ID_BCM47162		47162
#define BCMA_CHIP_ID_BCM5357		0x5357
#define BCMA_PKG_ID_BCM4717		9
#define BCMA_PKG_ID_BCM4718		10
#define BCMA_PKG_ID_BCM43224_FAB_SMIC	0xa

/* the wrapper of a core */
#define BCMA_IOCTL			0x0408
#define BCMA_IOST			0x0500
#define BCMA_RESET_CTL			0x0800

struct bcma_device_id {
	u16	manuf;
	u16	id;
	u8	rev;
	u8	class;
};
#define BCMA_ANY_MANUF	0xffff
#define BCMA_ANY_ID	0xffff
#define BCMA_ANY_REV	0xff
#define BCMA_ANY_CLASS	0xff
#define BCMA_CORE(m, i, r, c)	{ .manuf = (m), .id = (i), .rev = (r), .class = (c) }

struct bcma_bus;
struct bcma_device {
	struct bcma_bus		*bus;
	struct bcma_device_id	 id;
	struct device		 dev;		/* its name, for messages */
	struct device		*dma_dev;	/* the card */
	unsigned int		 irq;
	u8			 core_index;	/* its place in the chip's list */
	u32			 addr, wrap;	/* on the backplane */
	void __iomem		*io_addr;	/* NULL: not to be reached */
	void __iomem		*io_wrap;
	void			*drvdata;
};
#define bcma_get_drvdata(c)	((c)->drvdata)
#define bcma_set_drvdata(c, p)	((c)->drvdata = (p))

enum bcma_hosttype { BCMA_HOSTTYPE_PCI, BCMA_HOSTTYPE_SOC };
enum bcma_clkmode { BCMA_CLKMODE_FAST, BCMA_CLKMODE_DYNAMIC };

struct bcma_chipinfo {
	u16	id;
	u8	rev;
	u8	pkg;
};

struct bcma_boardinfo {
	u16	vendor;
	u16	type;
};

/* What a card's own memory (SPROM or OTP) says, as far as brcmsmac asks. */
struct ssb_sprom {
	u8	revision;
	u16	board_rev;
	u8	il0mac[6], et1mac[6];
	char	alpha2[2];
	u16	boardflags_lo, boardflags_hi, boardflags2_lo, boardflags2_hi;
	u8	ant_available_a, ant_available_bg;
	struct { s8 a0, a1, a2, a3; } antenna_gain;
	u8	txchain, rxchain, antswitch;
	struct {
		struct { u8 tssipos, extpa_gain, pdet_range, tr_iso, antswlut; } ghz2, ghz5;
	} fem;
	s8	rxpo2g;
	u8	rssismf2g, rssismc2g, rssisav2g;
	u16	pa0b0, pa0b1, pa0b2;
	struct {
		u8	itssi_2g, itssi_5g;
		u8	maxpwr_2g, maxpwr_5g, maxpwr_5gl, maxpwr_5gh;
		u16	pa_2g[3], pa_5g[3], pa_5gl[3], pa_5gh[3];
	} core_pwr_info[4];
	u16	cck2gpo, cddpo, stbcpo, bw40po, bwduppo;
	u32	ofdm2gpo, ofdm5gpo, ofdm5glpo, ofdm5ghpo;
	u16	mcs2gpo[8], mcs5gpo[8], mcs5glpo[8], mcs5ghpo[8];
	u8	tempthresh, tempoffset;
	u16	rawtempsense;
	u8	measpower, tempsense_slope, tempcorrx, tempsense_option;
	u8	freqoffset_corr, iqcal_swp_dis, hw_iqcal_en, phycal_tempdelta;
};

struct bcma_drv_cc { struct bcma_device *core; };

#define BCMA_CORES	16
struct bcma_bus {
	enum bcma_hosttype	 hosttype;
	struct pci_dev		*host_pci;
	void __iomem		*mmio;
	struct bcma_chipinfo	 chipinfo;
	struct bcma_boardinfo	 boardinfo;
	int			 nr_cores;
	struct bcma_device	 cores[BCMA_CORES];
	struct bcma_drv_cc	 drv_cc;
	struct bcma_device	*pcie, *wifi;
	struct ssb_sprom	 sprom;
	u16			 polarity;	/* of the PCIe receiver */
};

struct bcma_driver {
	const char	*name;
	const struct bcma_device_id *id_table;
	int		(*probe)(struct bcma_device *);
	void		(*remove)(struct bcma_device *);
	int		(*suspend)(struct bcma_device *);
	int		(*resume)(struct bcma_device *);
};
int	bcma_driver_register(struct bcma_driver *);
void	bcma_driver_unregister(struct bcma_driver *);

static inline u8 bcma_read8(struct bcma_device *c, u16 r) { return (readb(c->io_addr + r)); }
static inline u16 bcma_read16(struct bcma_device *c, u16 r) { return (readw(c->io_addr + r)); }
static inline u32 bcma_read32(struct bcma_device *c, u16 r) { return (readl(c->io_addr + r)); }
static inline void bcma_write8(struct bcma_device *c, u16 r, u8 v) { writeb(v, c->io_addr + r); }
static inline void bcma_write16(struct bcma_device *c, u16 r, u16 v) { writew(v, c->io_addr + r); }
static inline void bcma_write32(struct bcma_device *c, u16 r, u32 v) { writel(v, c->io_addr + r); }
static inline u32 bcma_aread32(struct bcma_device *c, u16 r) { return (readl(c->io_wrap + r)); }
static inline void bcma_awrite32(struct bcma_device *c, u16 r, u32 v) { writel(v, c->io_wrap + r); }

/* (keep: the bits of the old value that stay) */
static inline void bcma_maskset16(struct bcma_device *c, u16 r, u16 keep, u16 set) { bcma_write16(c, r, (bcma_read16(c, r) & keep) | set); }
static inline void bcma_maskset32(struct bcma_device *c, u16 r, u32 keep, u32 set) { bcma_write32(c, r, (bcma_read32(c, r) & keep) | set); }
#define bcma_mask16(c, r, keep)	bcma_maskset16(c, r, keep, 0)
#define bcma_mask32(c, r, keep)	bcma_maskset32(c, r, keep, 0)
#define bcma_set16(c, r, bits)	bcma_maskset16(c, r, 0xffff, bits)
#define bcma_set32(c, r, bits)	bcma_maskset32(c, r, 0xffffffff, bits)

bool	bcma_core_is_enabled(struct bcma_device *);
void	bcma_core_disable(struct bcma_device *, u32);
int	bcma_core_enable(struct bcma_device *, u32);
void	bcma_core_set_clockmode(struct bcma_device *, enum bcma_clkmode);

void	bcma_host_pci_up(struct bcma_bus *);
void	bcma_host_pci_down(struct bcma_bus *);
int	bcma_host_pci_irq_ctl(struct bcma_bus *, struct bcma_device *, bool);
void	bcma_core_pci_power_save(struct bcma_bus *, bool);

#include <linux/bcma/bcma_driver_chipcommon.h>
#endif
