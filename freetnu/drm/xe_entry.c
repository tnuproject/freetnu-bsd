/*
 * xe.kmod: Intel's graphics from Lunar Lake and Battlemage on, on top of
 * drm.kmod. The driver is Linux's (fromlinux/xe); here is the way in.
 */
#include "xe_device.h"
#include "xe_module.h"
#include "xe_pci.h"

#include <dev/pci/pcireg.h>
#include <gfx.h>

int	drm_sched_fence_slab_init(void);

static int xe_started;

static int
xe_match(struct device *parent, void *match, void *aux)
{
	struct pci_attach_args *pa = aux;

	return (pa->pa_function == 0 && xe_pci_match(pa->pa_id) != NULL ? 20 : 0);
}

static int
xe_intr(void *arg)
{
	return (xe_msi_handler(0, arg) != IRQ_NONE);
}

static void
xe_attach(struct device *parent, struct device *self, void *aux)
{
	struct xe_softc *sc = (struct xe_softc *)self;
	struct xe_device *xe = &sc->xe;
	struct drm_device *dev;
	int error;

	sc->pa = *(struct pci_attach_args *)aux;
	sc->card.pa = &sc->pa;
	sc->card.dev = self;
	sc->card.ro = &xe->ro;
	xe->pa = &sc->pa;
	xe->bst = sc->pa.pa_memt;
	xe->vga_regs = &sc->regs;
	printf("\n");

	/* registers and the graphics table: all of the first BAR */
	if (pci_mapreg_map(&sc->pa, PCI_MAPREG_START,
	    pci_mapreg_type(sc->pa.pa_pc, sc->pa.pa_tag, PCI_MAPREG_START),
	    BUS_SPACE_MAP_LINEAR, &sc->regs.bst, &sc->regs.bsh, &sc->regs.base,
	    &sc->regs.size, 0)) {
		printf("%s: can't map registers\n", self->dv_xname);
		return;
	}
	dev = xe_attach_drm(&sc->pa, self, linux_card_primary(&sc->pa), &xe->drm);
	if (dev == NULL) {
		printf("%s: drm attach failed\n", self->dv_xname);
		return;
	}
	sc->card.drm = dev;
	sc->card.pdev = dev->pdev;
	linux_card_add(&sc->card);
	atomic_set(&xe->irq.enabled, 0);
	if (linux_card_interrupt(&sc->card, xe_intr, xe) != 0)
		return;
	dev->pdev->irq = -1;

	if (!xe_started) {
		drm_sched_fence_slab_init();
		if (xe_module_start() != 0)
			return;
		xe_started = 1;
	}
	error = xe_pci_attach(dev->pdev, xe_pci_match(sc->pa.pa_id));
	if (error != 0) {
		atomic_set(&xe->irq.enabled, 0);
		printf("%s: the driver did not start (error %d)\n",
		    self->dv_xname, -error);
		return;
	}
	sc->running = true;
	linux_card_console(&sc->card);
}

static int
xe_activate(struct device *self, int act)
{
	struct xe_softc *sc = (struct xe_softc *)self;

	if (!sc->running)
		return (0);
	switch (act) {
	case DVACT_QUIESCE:
		return (-xe_pci_sleep(&sc->xe, true));
	case DVACT_WAKEUP:
		return (-xe_pci_sleep(&sc->xe, false));
	}
	return (0);
}

static const struct cfattach xe_ca = {
	sizeof(struct xe_softc), xe_match, xe_attach, NULL, xe_activate
};
static struct cfdriver xe_cd = { NULL, "xe", DV_DULL };

int
kmod_init(void)
{
	return (freetnu_gfx_attach(&xe_ca, &xe_cd, "xe"));
}
