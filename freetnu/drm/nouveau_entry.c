/*
 * nouveau, Linux's driver for NVIDIA's cards, on FreeTNU: what OpenBSD's
 * autoconf wants of a driver, around nouveau_drm.c.
 */
#include <sys/param.h>
#include <sys/systm.h>
#include <sys/device.h>
#include <machine/bus.h>
#include <dev/pci/pcireg.h>
#include <dev/pci/pcivar.h>
#include <dev/wscons/wsconsio.h>
#include <dev/wscons/wsdisplayvar.h>
#include <dev/rasops/rasops.h>

#include <linux/pci.h>
#include <drm/drm_device.h>
#include <drm/gpu_scheduler.h>

#include "gfx.h"
#include "linux_drm.h"

int drm_sched_fence_slab_init(void);
struct drm_device *nouveau_attach_drm(struct pci_attach_args *, struct device *, int primary);
int nouveau_start(struct pci_dev *);
int nouveau_sleep(struct drm_device *, bool suspend);
struct rasops_info *nouveau_rasops(struct drm_device *);

struct nouveau_softc {
	struct device		sc_dev;		/* must be first */
	struct linux_card	card;
	struct pci_attach_args	pa;
	struct rasops_info	ro;
	bool			running;
};

struct rasops_info *
nouveau_rasops(struct drm_device *dev)
{
	return (linux_card_of(dev->dev)->ro);
}

static int
nouveau_match(struct device *parent, void *match, void *aux)
{
	struct pci_attach_args *pa = aux;

	return (PCI_VENDOR(pa->pa_id) == 0x10de &&
	    PCI_CLASS(pa->pa_class) == PCI_CLASS_DISPLAY ? 20 : 0);
}

static void
nouveau_attach(struct device *parent, struct device *self, void *aux)
{
	static bool started;
	struct nouveau_softc *sc = (struct nouveau_softc *)self;
	struct drm_device *dev;
	int error;

	sc->pa = *(struct pci_attach_args *)aux;
	sc->card.pa = &sc->pa;
	sc->card.dev = self;
	sc->card.ro = &sc->ro;
	printf("\n");
	dev = nouveau_attach_drm(&sc->pa, self, linux_card_primary(&sc->pa));
	if (dev == NULL) {
		printf("%s: drm attach failed\n", self->dv_xname);
		return;
	}
	sc->card.drm = dev;
	sc->card.pdev = dev->pdev;
	linux_card_add(&sc->card);
	if (!started) {
		drm_sched_fence_slab_init();
		started = true;
	}
	pci_set_master(dev->pdev);
	error = nouveau_start(dev->pdev);
	if (error != 0) {
		printf("%s: the driver did not start (error %d)\n",
		    self->dv_xname, -error);
		return;
	}
	sc->running = true;
	linux_card_console(&sc->card);
}

static int
nouveau_activate(struct device *self, int act)
{
	struct nouveau_softc *sc = (struct nouveau_softc *)self;

	if (!sc->running)
		return (0);
	switch (act) {
	case DVACT_QUIESCE:
		return (-nouveau_sleep(sc->card.drm, true));
	case DVACT_WAKEUP:
		return (-nouveau_sleep(sc->card.drm, false));
	}
	return (0);
}

static const struct cfattach nouveau_ca = {
	sizeof(struct nouveau_softc), nouveau_match, nouveau_attach, NULL,
	nouveau_activate
};
static struct cfdriver nouveau_cd = { NULL, "nouveau", DV_DULL };

int
kmod_init(void)
{
	return (freetnu_gfx_attach(&nouveau_ca, &nouveau_cd, "nouveau"));
}
