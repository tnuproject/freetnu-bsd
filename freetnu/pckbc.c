/*
 * PS/2 touchpads. The keyboard controller is Rust's (drivers/keyboard.rs),
 * which knows how to talk to a keyboard and to a mouse. Touchpads from
 * Synaptics, ALPS and Elantech on the mouse port begin as a mouse too, and say
 * where the fingers are only to who knows the maker's own language: that is
 * OpenBSD's pms(4), unchanged.
 *
 * This file is what pms(4) stands on: pckbc(4) below it (commands to the mouse
 * port and what comes from there) and wsmouse(4) above it, whose events go to
 * /dev/input (drivers/ps2pad.rs). One thread asks the port what it is, once
 * the system runs. What is no touchpad goes back to Rust's mouse.
 */
#include <sys/param.h>
#include <sys/systm.h>
#include <sys/device.h>
#include <sys/kernel.h>
#include <sys/kthread.h>
#include <sys/rwlock.h>

#include <machine/bus.h>
#include <dev/ic/pckbcvar.h>
#include <dev/pci/pcivar.h>
#include <dev/pckbc/pmsreg.h>
#include <dev/wscons/wsconsio.h>
#include <dev/wscons/wsmousevar.h>

#include <freetnu.h>

#define AUX_ACK		0xfa
#define AUX_RESEND	0xfe

struct pckbc_freetnu_softc {
	struct device	 sc_dev;
	pckbc_inputfcn	 sc_input;
	void		*sc_arg;
	struct rwlock	 sc_lock;	/* one command at a time */
	int		 sc_busy;	/* what comes is an answer */
};

int	pckbc_freetnu_match(struct device *, void *, void *);
void	pckbc_freetnu_attach(struct device *, struct device *, void *);

const struct cfattach pckbc_freetnu_ca = {
	sizeof(struct pckbc_freetnu_softc), pckbc_freetnu_match,
	pckbc_freetnu_attach
};

struct cfdriver pckbc_cd = {
	NULL, "pckbc", DV_DULL
};

/* the touchpad's half of wsmouse(4); a trackpoint has one of its own */
#define PAD_SLOTS	10
struct wsmouse_softc {
	struct device	 sc_dev;
	const struct wsmouse_accessops *sc_ops;
	void		*sc_cookie;
	struct wsmousehw sc_hw;
	void		*sc_pad;	/* NULL: a mouse */
	u_int		 sc_buttons;
	int		 sc_dx, sc_dy, sc_dz;
	int		 sc_contacts;
	struct freetnu_touch sc_touch[PAD_SLOTS];
};

int	wsmouse_match(struct device *, void *, void *);
void	wsmouse_attach(struct device *, struct device *, void *);

const struct cfattach wsmouse_ca = {
	sizeof(struct wsmouse_softc), wsmouse_match, wsmouse_attach
};

struct cfdriver wsmouse_cd = {
	NULL, "wsmouse", DV_DULL
};

/* ------------------------------------------------------------- pckbc(4) */

/* The next byte from the port, within so many ms; -1: none came. */
static int
aux_wait(struct pckbc_freetnu_softc *sc, int ms)
{
	uint64_t end = freetnu_uptime_us() + ms * 1000ULL;
	int c;

	while ((c = freetnu_aux_get()) < 0) {
		if (freetnu_uptime_us() >= end)
			return (-1);
		if (freetnu_can_sleep())
			freetnu_ksleep(freetnu_aux_chan(), 5, 0);
		else
			delay(100);
	}
	return (c);
}

static int
aux_cmd(struct pckbc_freetnu_softc *sc, u_char *cmd, int len, int resplen,
    u_char *resp)
{
	int c, i, n, tries, error = 0;

	rw_enter_write(&sc->sc_lock);
	sc->sc_busy = 1;
	/* (what came before the question is no answer) */
	for (n = 0; n < 64 && freetnu_aux_get() >= 0; n++)
		;
	for (i = 0; i < len && error == 0; i++) {
		error = EIO;
		for (tries = 0; tries < 4 && error == EIO; tries++) {
			if (freetnu_aux_put(cmd[i]) != 0) {
				error = ENXIO;
				break;
			}
			/* a movement that was under way comes first */
			for (n = 0; n < 16; n++) {
				c = aux_wait(sc, 250);
				if (c == AUX_ACK)
					error = 0;
				if (c < 0)
					error = ETIMEDOUT;
				if (c < 0 || c == AUX_ACK || c == AUX_RESEND)
					break;
			}
		}
	}
	/* a reset takes its time, the rest does not */
	for (i = 0; i < resplen && error == 0; i++) {
		c = aux_wait(sc, cmd[0] == PMS_RESET ? 2000 : 500);
		if (c < 0)
			error = ETIMEDOUT;
		else if (resp != NULL)
			resp[i] = c;
	}
	sc->sc_busy = 0;
	rw_exit_write(&sc->sc_lock);
	return (error);
}

int
pckbc_poll_cmd(pckbc_tag_t self, pckbc_slot_t slot, u_char *cmd, int len,
    int resplen, u_char *resp, int slow)
{
	return (aux_cmd(self, cmd, len, resplen, resp));
}

int
pckbc_enqueue_cmd(pckbc_tag_t self, pckbc_slot_t slot, u_char *cmd, int len,
    int resplen, int sync, u_char *resp)
{
	return (aux_cmd(self, cmd, len, resplen, resp));
}

void
pckbc_flush(pckbc_tag_t self, pckbc_slot_t slot)
{
	int n;

	for (n = 0; n < 64 && freetnu_aux_get() >= 0; n++)
		;
}

/* (the port stays on for as long as it is ours: a disabled pad says nothing) */
void
pckbc_slot_enable(pckbc_tag_t self, pckbc_slot_t slot, int on)
{
}

void
pckbc_set_inputhandler(pckbc_tag_t self, pckbc_slot_t slot,
    pckbc_inputfcn func, void *arg, char *name)
{
	struct pckbc_freetnu_softc *sc = self;

	sc->sc_input = func;
	sc->sc_arg = arg;
}

static int
pckbc_print(void *aux, const char *pnp)
{
	return (pnp == NULL ? UNCONF : QUIET);
}

static struct wsmouse_softc *
pckbc_pad(void)
{
	struct wsmouse_softc *ws;
	int i;

	for (i = 0; i < wsmouse_cd.cd_ndevs; i++) {
		ws = wsmouse_cd.cd_devs[i];
		if (ws != NULL && ws->sc_pad != NULL)
			return (ws);
	}
	return (NULL);
}

static void
pckbc_thread(void *arg)
{
	struct pckbc_freetnu_softc *sc = arg;
	struct pckbc_attach_args pa;
	struct wsmouse_softc *ws;
	int c, i, s;

	if (freetnu_aux_claim(1) != 0)
		kthread_exit(0);
	memset(&pa, 0, sizeof(pa));
	pa.pa_tag = sc;
	pa.pa_slot = PCKBC_AUX_SLOT;
	if (config_found(&sc->sc_dev, &pa, pckbc_print) == NULL) {
		freetnu_aux_claim(0);
		kthread_exit(0);
	}
	if (pckbc_pad() == NULL) {
		freetnu_aux_claim(2);
		kthread_exit(0);
	}
	for (i = 0; i < wsmouse_cd.cd_ndevs; i++) {
		ws = wsmouse_cd.cd_devs[i];
		if (ws != NULL)
			ws->sc_ops->enable(ws->sc_cookie);
	}
	for (;;) {
		/* (a wake-up can get lost: the time limit is for that) */
		if (sc->sc_busy || (c = freetnu_aux_get()) < 0) {
			freetnu_ksleep(freetnu_aux_chan(),
			    sc->sc_busy ? 20 : 2000, 0);
			continue;
		}
		s = spltty();
		sc->sc_input(sc->sc_arg, c);
		splx(s);
	}
}

static void
pckbc_begin(void *arg)
{
	if (kthread_create(pckbc_thread, arg, NULL, "ps2pad"))
		printf("pckbc0: cannot create the thread\n");
}

int
pckbc_freetnu_match(struct device *parent, void *match, void *aux)
{
	struct pcibus_attach_args *pba = aux;

	return (strcmp(pba->pba_busname, "pckbc") == 0);
}

void
pckbc_freetnu_attach(struct device *parent, struct device *self, void *aux)
{
	struct pckbc_freetnu_softc *sc = (struct pckbc_freetnu_softc *)self;

	printf(": the mouse port\n");
	rw_init(&sc->sc_lock, "auxcmd");
	kthread_create_deferred(pckbc_begin, sc);
}

/* ----------------------------------------------------------- wsmouse(4) */

int
wsmousedevprint(void *aux, const char *pnp)
{
	if (pnp != NULL)
		printf("wsmouse at %s", pnp);
	return (UNCONF);
}

int
wsmouse_match(struct device *parent, void *match, void *aux)
{
	return (1);
}

void
wsmouse_attach(struct device *parent, struct device *self, void *aux)
{
	struct wsmouse_softc *sc = (struct wsmouse_softc *)self;
	struct wsmousedev_attach_args *ap = aux;

	sc->sc_ops = ap->accessops;
	sc->sc_cookie = ap->accesscookie;
	printf("\n");
}

struct wsmousehw *
wsmouse_get_hw(struct device *dev)
{
	return (&((struct wsmouse_softc *)dev)->sc_hw);
}

/* The driver knows its touchpad: /dev/input gets a device. */
int
wsmouse_configure(struct device *dev, struct wsmouse_param *params, u_int n)
{
	struct wsmouse_softc *sc = (struct wsmouse_softc *)dev;
	struct wsmousehw *hw = &sc->sc_hw;
	struct freetnu_pad pad;

	if (sc->sc_pad != NULL)
		return (0);
	if (hw->x_max <= hw->x_min || hw->y_max <= hw->y_min)
		return (EINVAL);
	memset(&pad, 0, sizeof(pad));
	switch (hw->type) {
	case WSMOUSE_TYPE_ALPS:
		pad.maker = FREETNU_PAD_ALPS;
		break;
	case WSMOUSE_TYPE_ELANTECH:
		pad.maker = FREETNU_PAD_ELANTECH;
		/* (the later ones have 800 dpi unless they say otherwise) */
		if (hw->h_res == 0 && hw->x_max > 1152)
			hw->h_res = hw->v_res = 31;
		break;
	default:
		pad.maker = FREETNU_PAD_SYNAPTICS;
		break;
	}
	pad.clickpad = hw->hw_type == WSMOUSEHW_CLICKPAD;
	pad.slots = MIN(hw->mt_slots, PAD_SLOTS);
	pad.x_min = hw->x_min;
	pad.x_max = hw->x_max;
	pad.y_min = hw->y_min;
	pad.y_max = hw->y_max;
	pad.x_res = hw->h_res;
	pad.y_res = hw->v_res;
	sc->sc_pad = freetnu_pad_new(&pad);
	return (sc->sc_pad == NULL ? ENXIO : 0);
}

void
wsmouse_buttons(struct device *dev, u_int buttons)
{
	((struct wsmouse_softc *)dev)->sc_buttons = buttons;
}

void
wsmouse_motion(struct device *dev, int dx, int dy, int dz, int dw)
{
	struct wsmouse_softc *sc = (struct wsmouse_softc *)dev;

	sc->sc_dx += dx;
	sc->sc_dy += dy;
	sc->sc_dz += dz;
}

void
wsmouse_position(struct device *dev, int x, int y)
{
	struct wsmouse_softc *sc = (struct wsmouse_softc *)dev;

	sc->sc_touch[0].x = x;
	sc->sc_touch[0].y = y;
}

void
wsmouse_touch(struct device *dev, int pressure, int contacts)
{
	struct wsmouse_softc *sc = (struct wsmouse_softc *)dev;

	sc->sc_touch[0].z = pressure;
	sc->sc_contacts = pressure <= 0 ? 0 : MAX(contacts, 1);
}

void
wsmouse_mtstate(struct device *dev, int slot, int x, int y, int pressure)
{
	struct wsmouse_softc *sc = (struct wsmouse_softc *)dev;

	if (slot < 0 || slot >= PAD_SLOTS)
		return;
	/* (whoever leaves has no place) */
	if (pressure > 0) {
		sc->sc_touch[slot].x = x;
		sc->sc_touch[slot].y = y;
	}
	sc->sc_touch[slot].z = pressure;
}

void
wsmouse_set(struct device *dev, enum wsmouseval type, int value, int aux)
{
	struct wsmouse_softc *sc = (struct wsmouse_softc *)dev;

	if (aux < 0 || aux >= PAD_SLOTS)
		return;
	switch (type) {
	case WSMOUSE_REL_X:
	case WSMOUSE_MT_REL_X:
		sc->sc_touch[aux].x += value;
		break;
	case WSMOUSE_REL_Y:
	case WSMOUSE_MT_REL_Y:
		sc->sc_touch[aux].y += value;
		break;
	case WSMOUSE_ABS_X:
	case WSMOUSE_MT_ABS_X:
		sc->sc_touch[aux].x = value;
		break;
	case WSMOUSE_ABS_Y:
	case WSMOUSE_MT_ABS_Y:
		sc->sc_touch[aux].y = value;
		break;
	case WSMOUSE_PRESSURE:
	case WSMOUSE_MT_PRESSURE:
		/* (a finger that nobody has announced is not there) */
		if (sc->sc_hw.mt_slots == 0 || sc->sc_touch[aux].z > 0)
			sc->sc_touch[aux].z = value;
		break;
	case WSMOUSE_CONTACTS:
		sc->sc_contacts = value;
		break;
	case WSMOUSE_TOUCH_WIDTH:
		break;
	}
}

void
wsmouse_input_sync(struct device *dev)
{
	struct wsmouse_softc *sc = (struct wsmouse_softc *)dev;

	if (sc->sc_pad != NULL)
		freetnu_pad_frame(sc->sc_pad, sc->sc_buttons, sc->sc_contacts,
		    sc->sc_touch);
	else
		freetnu_mouse(sc->sc_dx, sc->sc_dy, sc->sc_dz, sc->sc_buttons);
	sc->sc_dx = sc->sc_dy = sc->sc_dz = 0;
}

/* (only for the older of OpenBSD's ioctls, which nobody calls here) */
int
wsmouse_set_mode(struct device *dev, int mode)
{
	return (0);
}
