/*
 * The machine-dependent half of pci(9) (machine/pci_machdep.h): PCI
 * configuration space and interrupts, on the FreeTNU kernel
 * (kernel/src/drivers/pci.rs, irq.rs).
 */
#include <sys/param.h>
#include <sys/systm.h>
#include <sys/device.h>
#include <sys/malloc.h>

#include <machine/bus.h>
#include <machine/intr.h>

#include <dev/pci/pcireg.h>
#include <dev/pci/pcivar.h>

#include <freetnu.h>

struct extent *pciio_ex;
struct extent *pcimem_ex;
struct extent *pcibus_ex;

/* the pci(4) bus whose devices are being looked at */
static struct device *pci_attaching;

void
pci_attach_hook(struct device *parent, struct device *self,
    struct pcibus_attach_args *pba)
{
	pci_attaching = self;
}

int
pci_bus_maxdevs(pci_chipset_tag_t pc, int busno)
{
	return (32);
}

pcitag_t
pci_make_tag(pci_chipset_tag_t pc, int bus, int device, int function)
{
	if (bus >= 256 || device >= 32 || function >= 8)
		panic("pci_make_tag: bad request");
	return ((bus << 16) | (device << 11) | (function << 8));
}

void
pci_decompose_tag(pci_chipset_tag_t pc, pcitag_t tag, int *bp, int *dp, int *fp)
{
	if (bp != NULL)
		*bp = (tag >> 16) & 0xff;
	if (dp != NULL)
		*dp = (tag >> 11) & 0x1f;
	if (fp != NULL)
		*fp = (tag >> 8) & 0x7;
}

/*
 * The first 256 bytes of each function are reached through ports
 * 0xcf8/0xcfc, the rest of a PCI Express function through memory
 * (kernel/src/drivers/pci.rs).
 */
int
pci_conf_size(pci_chipset_tag_t pc, pcitag_t tag)
{
	return (freetnu_pci_conf_size((tag >> 16) & 0xff, (tag >> 11) & 0x1f,
	    (tag >> 8) & 0x7));
}

pcireg_t
pci_conf_read(pci_chipset_tag_t pc, pcitag_t tag, int reg)
{
	if (reg < 0 || reg >= PCIE_CONFIG_SPACE_SIZE)
		return (0xffffffff);
	return (freetnu_pci_read((tag >> 16) & 0xff, (tag >> 11) & 0x1f,
	    (tag >> 8) & 0x7, reg));
}

void
pci_conf_write(pci_chipset_tag_t pc, pcitag_t tag, int reg, pcireg_t data)
{
	if (reg < 0 || reg >= PCIE_CONFIG_SPACE_SIZE)
		return;
	freetnu_pci_write((tag >> 16) & 0xff, (tag >> 11) & 0x1f,
	    (tag >> 8) & 0x7, reg, data);
}

/*
 * A device is left alone, not even its registers sized, when a driver of
 * the Rust kernel has it or when no driver here would take it. A driver that
 * looks for another device (i915: the chipset it belongs to, by the ISA
 * bridge) is shown all of them.
 */
extern int pci_finding;

/*
 * Cards that Linux's drivers know and OpenBSD's do not, though they have a
 * chip that OpenBSD's driver knows by another number: other makers' names for
 * it, or variants that only firmware or strapping tells apart.  The driver is
 * shown the number it knows.  Each pair is one chip for both of Linux's
 * entries (its tables, 7.4).
 */
static const struct { uint16_t v, p, as_v, as_p; } pci_alias[] = {
	/* em: I219 of Nova Lake, same as Wildcat Lake's */
	{ 0x8086, 0x57b9, 0x8086, 0x57b7 }, { 0x8086, 0x57ba, 0x8086, 0x57b8 },
	/* ixl: X710 10G/1G Base-T, X722, and the N3000 card */
	{ 0x8086, 0x104f, 0x8086, 0x1580 }, { 0x8086, 0x0dd2, 0x8086, 0x15ff },
	{ 0x8086, 0x0dda, 0x8086, 0x37d0 }, { 0x8086, 0x0cf8, 0x8086, 0x1572 },
	{ 0x8086, 0x0d58, 0x8086, 0x158b },
	/* ngbe: WX1860 with its own copper PHYs */
	{ 0x8088, 0x0100, 0x8088, 0x0101 }, { 0x8088, 0x0103, 0x8088, 0x0101 },
	{ 0x8088, 0x0105, 0x8088, 0x0101 }, { 0x8088, 0x0107, 0x8088, 0x0101 },
	{ 0x8088, 0x0109, 0x8088, 0x0101 }, { 0x8088, 0x010a, 0x8088, 0x0101 },
	/* bnxt: partitions, SFP variants; the firmware says the rest */
	{ 0x14e4, 0x1604, 0x14e4, 0x1614 }, { 0x14e4, 0x1605, 0x14e4, 0x1614 },
	{ 0x14e4, 0x16c0, 0x14e4, 0x16d9 }, { 0x14e4, 0x16cc, 0x14e4, 0x16d9 },
	{ 0x14e4, 0x16d4, 0x14e4, 0x16d0 }, { 0x14e4, 0x16de, 0x14e4, 0x16d6 },
	{ 0x14e4, 0x16e7, 0x14e4, 0x16d1 }, { 0x14e4, 0x16e8, 0x14e4, 0x16d2 },
	{ 0x14e4, 0x16e9, 0x14e4, 0x16d5 }, { 0x14e4, 0x16ea, 0x14e4, 0x16d5 },
	{ 0x14e4, 0x16eb, 0x14e4, 0x16d6 }, { 0x14e4, 0x16ec, 0x14e4, 0x16d7 },
	{ 0x14e4, 0x16ed, 0x14e4, 0x16d7 }, { 0x14e4, 0x16ee, 0x14e4, 0x16d8 },
	{ 0x14e4, 0x16ef, 0x14e4, 0x16d8 }, { 0x14e4, 0x1800, 0x14e4, 0x1752 },
	{ 0x14e4, 0x1801, 0x14e4, 0x1751 }, { 0x14e4, 0x1802, 0x14e4, 0x1750 },
	{ 0x14e4, 0x1803, 0x14e4, 0x1752 }, { 0x14e4, 0x1804, 0x14e4, 0x1751 },
	{ 0x14e4, 0x1805, 0x14e4, 0x1750 },
	/* bge: 5702FE, 5750 */
	{ 0x14e4, 0x164d, 0x14e4, 0x16a6 }, { 0x14e4, 0x1676, 0x14e4, 0x1677 },
	/* re, rge: other names of the RTL8168, 8125, 8127 */
	{ 0x0001, 0x8168, 0x10ec, 0x8168 }, { 0x10ff, 0x8168, 0x10ec, 0x8168 },
	{ 0x10ec, 0x8162, 0x10ec, 0x8125 }, { 0x10ec, 0x0e10, 0x10ec, 0x8127 },
	/* rl: other names of the RTL8139 */
	{ 0x11db, 0x1234, 0x10ec, 0x8139 }, { 0x1432, 0x9130, 0x10ec, 0x8139 },
	{ 0x02ac, 0x1012, 0x10ec, 0x8139 }, { 0x018a, 0x0106, 0x10ec, 0x8139 },
	{ 0x1743, 0x8139, 0x10ec, 0x8139 }, { 0x021b, 0x8139, 0x10ec, 0x8139 },
	{ 0x16ec, 0xab06, 0x10ec, 0x8139 },
	/* msk: 88E8075, SK-9E21M */
	{ 0x11ab, 0x4373, 0x11ab, 0x4370 },
	/* ale */
	{ 0x1969, 0x1066, 0x1969, 0x1026 },
	/* dc: other names of ADMtek's Centaur */
	{ 0x104a, 0x0981, 0x1317, 0x0985 }, { 0x104a, 0x2774, 0x1317, 0x0985 },
	{ 0x1259, 0xa120, 0x1317, 0x0985 }, { 0x1113, 0x9511, 0x1317, 0x0985 },
	{ 0x1186, 0x1541, 0x1317, 0x0985 }, { 0x1186, 0x1591, 0x1317, 0x0985 },
	{ 0x1626, 0x8410, 0x1317, 0x0985 }, { 0x14ea, 0xab08, 0x1317, 0x0985 },
	/* pcn, stge, xl, ne */
	{ 0x1023, 0x2000, 0x1022, 0x2000 },
	{ 0x1186, 0x9021, 0x13f0, 0x9021 }, { 0x1186, 0x4020, 0x1186, 0x4000 },
	{ 0x10b7, 0x9054, 0x10b7, 0x9055 }, { 0x10b7, 0x1201, 0x10b7, 0x9805 },
	{ 0x10b7, 0x1202, 0x10b7, 0x9805 }, { 0x10b7, 0x9210, 0x10b7, 0x9201 },
	{ 0x1050, 0x5a5a, 0x1050, 0x0940 }, { 0x12c3, 0x0058, 0x10ec, 0x8029 },
	{ 0x12c3, 0x5598, 0x10ec, 0x8029 },
	/* ral: RT2800 to RT5360 of other makers (the chip says which) */
	{ 0x1462, 0x1059, 0x1814, 0x0681 },
	{ 0x1462, 0x891a, 0x1814, 0x3090 }, { 0x1814, 0x3390, 0x1814, 0x3090 },
	{ 0x1432, 0x7711, 0x1814, 0x3592 }, { 0x1432, 0x7722, 0x1814, 0x3592 },
	{ 0x1814, 0x359f, 0x1814, 0x3592 }, { 0x1814, 0x5362, 0x1814, 0x5360 },
	/* Atheros AR5212 under other numbers (as Linux's ath5k has them) */
	{ 0x168c, 0x0014, 0x168c, 0x0013 }, { 0x168c, 0x0015, 0x168c, 0x0013 },
	{ 0x168c, 0x0016, 0x168c, 0x0013 }, { 0x168c, 0x0017, 0x168c, 0x0013 },
	{ 0x168c, 0x0018, 0x168c, 0x0013 }, { 0x168c, 0x0019, 0x168c, 0x0013 },
	{ 0x168c, 0xff16, 0x168c, 0x001a }, { 0x168c, 0xff1a, 0x168c, 0x001d },
	{ 0x168c, 0xff1b, 0x168c, 0x001c },
	/* rtw: RTL8185 */
	{ 0x1799, 0x700f, 0x10ec, 0x8185 }, { 0x1186, 0x3301, 0x10ec, 0x8185 },
	{ 0x1432, 0x7106, 0x10ec, 0x8185 },
	/* bwfm: the BCM43602 for one band only */
	{ 0x14e4, 0x43bb, 0x14e4, 0x43ba }, { 0x14e4, 0x43bc, 0x14e4, 0x43ba },
	{ 0x14e4, 0xaa52, 0x14e4, 0x43ba },
};

static void
pci_known_as(struct pci_attach_args *pa)
{
	int i;

	for (i = 0; i < nitems(pci_alias); i++) {
		if (PCI_VENDOR(pa->pa_id) != pci_alias[i].v ||
		    PCI_PRODUCT(pa->pa_id) != pci_alias[i].p)
			continue;
		pa->pa_id = PCI_ID_CODE(pci_alias[i].as_v, pci_alias[i].as_p);
		return;
	}
}


int
pci_probe_device_hook(pci_chipset_tag_t pc, struct pci_attach_args *pa)
{
	if (pci_finding)
		return (0);
	if (freetnu_pci_claimed(pa->pa_bus, pa->pa_device, pa->pa_function))
		return (1);
	pci_known_as(pa);
	if (pci_attaching != NULL &&
	    config_search(NULL, pci_attaching, pa) == NULL)
		return (1);
	return (0);
}

void
pci_dev_postattach(struct device *dev, struct pci_attach_args *pa)
{
}

pcireg_t
pci_min_powerstate(pci_chipset_tag_t pc, pcitag_t tag)
{
	return (PCI_PMCSR_STATE_D3);
}

void
pci_set_powerstate_md(pci_chipset_tag_t pc, pcitag_t tag, int state, int pre)
{
}

/* ---- interrupts ---- */

/* pci_intr_handle_t: `line' says which kind, `pin' the MSI-X entry */
#define IH_INTX		0x100
#define IH_MSI		0x200
#define IH_MSIX		0x300
#define IH_KIND(ih)	((ih).line & 0xf00)

static uint32_t
tag_caps(pcitag_t tag)
{
	return (freetnu_intr_caps((tag >> 16) & 0xff, (tag >> 11) & 0x1f,
	    (tag >> 8) & 0x7));
}

int
pci_intr_map_msi(struct pci_attach_args *pa, pci_intr_handle_t *ihp)
{
	if ((pa->pa_flags & PCI_FLAGS_MSI_ENABLED) == 0 ||
	    (tag_caps(pa->pa_tag) & FREETNU_CAP_MSI) == 0)
		return (1);
	ihp->tag = pa->pa_tag;
	ihp->line = IH_MSI;
	ihp->pin = 0;
	return (0);
}

/* several vectors of one MSI capability: not provided (MSI-X is) */
int
pci_intr_enable_msivec(struct pci_attach_args *pa, int num_vec)
{
	return (1);
}

int
pci_intr_map_msivec(struct pci_attach_args *pa, int vec,
    pci_intr_handle_t *ihp)
{
	if (vec == 0)
		return (pci_intr_map_msi(pa, ihp));
	return (1);
}

int
pci_intr_map_msix(struct pci_attach_args *pa, int vec, pci_intr_handle_t *ihp)
{
	uint32_t caps = tag_caps(pa->pa_tag);

	if ((pa->pa_flags & PCI_FLAGS_MSI_ENABLED) == 0 ||
	    (caps & FREETNU_CAP_MSIX) == 0 || vec < 0 || vec >= (caps >> 16))
		return (1);
	ihp->tag = pa->pa_tag;
	ihp->line = IH_MSIX;
	ihp->pin = vec;
	return (0);
}

int
pci_intr_map(struct pci_attach_args *pa, pci_intr_handle_t *ihp)
{
	int line;

	if (pa->pa_intrpin == PCI_INTERRUPT_PIN_NONE)
		return (1);
	line = freetnu_intr_line(pa->pa_bus, pa->pa_device, pa->pa_function);
	if (line < 0) {
		printf(": no legacy interrupt line is routed to it");
		return (1);
	}
	ihp->tag = pa->pa_tag;
	ihp->line = IH_INTX | line;
	ihp->pin = pa->pa_intrpin;
	return (0);
}

const char *
pci_intr_string(pci_chipset_tag_t pc, pci_intr_handle_t ih)
{
	static char irqstr[32];

	switch (IH_KIND(ih)) {
	case IH_MSI:
		return ("msi");
	case IH_MSIX:
		return ("msix");
	}
	snprintf(irqstr, sizeof(irqstr), "irq %d", ih.line & 0xff);
	return (irqstr);
}

struct freetnu_intrhand {
	int		(*ih_fun)(void *);
	void		*ih_arg;
	int		ih_level;
	uint64_t	ih_handle;
};

/*
 * Every interrupt of a C driver comes through here: with the kernel lock
 * held, at the level the driver asked for, and followed by the soft
 * interrupts it made pending.
 */
static int
freetnu_intr(void *v)
{
	struct freetnu_intrhand *ih = v;
	int s, r;

	s = freetnu_intr_enter(ih->ih_level);
	r = (*ih->ih_fun)(ih->ih_arg);
	freetnu_intr_leave(s);
	return (r);
}

void *
pci_intr_establish_cpu(pci_chipset_tag_t pc, pci_intr_handle_t ih, int level,
    struct cpu_info *ci, int (*func)(void *), void *arg, const char *what)
{
	struct freetnu_intrhand *h;
	int bus, dev, fun, kind;

	pci_decompose_tag(pc, ih.tag, &bus, &dev, &fun);
	switch (IH_KIND(ih)) {
	case IH_MSI:
		kind = FREETNU_INTR_MSI;
		break;
	case IH_MSIX:
		kind = FREETNU_INTR_MSIX;
		break;
	case IH_INTX:
		kind = FREETNU_INTR_INTX;
		break;
	default:
		return (NULL);
	}
	h = malloc(sizeof(*h), M_DEVBUF, cold ? M_NOWAIT : M_WAITOK);
	if (h == NULL)
		return (NULL);
	h->ih_fun = func;
	h->ih_arg = arg;
	/* IPL_MPSAFE: the handler does not need the kernel lock; it has it */
	h->ih_level = level & 0xff;
	h->ih_handle = freetnu_intr_establish(bus, dev, fun, kind,
	    kind == FREETNU_INTR_MSIX ? ih.pin : 0, freetnu_intr, h, what);
	if (h->ih_handle == 0) {
		free(h, M_DEVBUF, sizeof(*h));
		return (NULL);
	}
	return (h);
}

void *
pci_intr_establish(pci_chipset_tag_t pc, pci_intr_handle_t ih, int level,
    int (*func)(void *), void *arg, const char *what)
{
	return (pci_intr_establish_cpu(pc, ih, level, NULL, func, arg, what));
}

void
pci_intr_disestablish(pci_chipset_tag_t pc, void *cookie)
{
	struct freetnu_intrhand *h = cookie;

	freetnu_intr_disestablish(h->ih_handle);
	free(h, M_DEVBUF, sizeof(*h));
}

/* the MSI-X table of a device, for pci(4)'s suspend and resume */
int
pci_msix_table_map(pci_chipset_tag_t pc, pcitag_t tag,
    bus_space_tag_t memt, bus_space_handle_t *memh)
{
	bus_addr_t base;
	pcireg_t reg, table, type;
	int bir, offset;
	int off, tblsz;

	if (pci_get_capability(pc, tag, PCI_CAP_MSIX, &off, &reg) == 0)
		return (1);
	table = pci_conf_read(pc, tag, off + PCI_MSIX_TABLE);
	bir = (table & PCI_MSIX_TABLE_BIR);
	offset = (table & PCI_MSIX_TABLE_OFF);
	tblsz = PCI_MSIX_MC_TBLSZ(reg) + 1;

	bir = PCI_MAPREG_START + bir * 4;
	type = pci_mapreg_type(pc, tag, bir);
	if (pci_mapreg_info(pc, tag, bir, type, &base, NULL, NULL) ||
	    _bus_space_map(memt, base + offset, tblsz * 16, 0, memh))
		return (1);
	return (0);
}

void
pci_msix_table_unmap(pci_chipset_tag_t pc, pcitag_t tag,
    bus_space_tag_t memt, bus_space_handle_t memh)
{
	pcireg_t reg;
	int tblsz;

	if (pci_get_capability(pc, tag, PCI_CAP_MSIX, NULL, &reg) == 0)
		panic("%s: no msix capability", __func__);
	tblsz = PCI_MSIX_MC_TBLSZ(reg) + 1;
	_bus_space_unmap(memt, memh, tblsz * 16, NULL);
}
