/*
 * USB serial adapters and modems: what ucom(4) is in OpenBSD, without its
 * terminals. The chips' drivers above (uftdi, uplcom, umodem, ...) are
 * OpenBSD's and unchanged; the terminal /dev/ttyUSB0 or /dev/ttyACM0 is
 * kernel/src/drivers/ttyusb.rs.
 *
 * One transfer goes in each direction at a time. Nothing is asked of the
 * device while its reader has no room; the chip then holds the other side
 * back if the line has the wires for that.
 */
#include <sys/param.h>
#include <sys/systm.h>
#include <sys/device.h>
#include <sys/malloc.h>
#include <sys/rwlock.h>
#include <sys/tty.h>

#include <machine/bus.h>

#include <dev/usb/usb.h>
#include <dev/usb/usbdi.h>
#include <dev/usb/usbdi_util.h>
#include <dev/usb/usbdivar.h>
#include <dev/usb/ucomvar.h>

#include <freetnu.h>

/* In Rust. */
int	freetnu_tty_new(void *sc, uint32_t uid, int iface, int port, int modem);
void	freetnu_tty_gone(int num);
/* 0: no more for now, freetnu_ucom_more() says when */
int	freetnu_tty_input(int num, const u_char *p, uint32_t len);
void	freetnu_tty_sent(int num);
void	freetnu_tty_status(int num, u_char lsr, u_char msr);

uint32_t freetnu_usb_uid(struct usbd_device *);

struct ucom_softc {
	struct device		 sc_dev;
	struct usbd_device	*sc_uparent;
	struct usbd_interface	*sc_iface;
	int			 sc_bulkin_no;
	struct usbd_pipe	*sc_bulkin_pipe;
	struct usbd_xfer	*sc_ixfer;
	u_char			*sc_ibuf;
	u_int			 sc_ibufsize;
	u_int			 sc_ibufsizepad;
	int			 sc_bulkout_no;
	struct usbd_pipe	*sc_bulkout_pipe;
	struct usbd_xfer	*sc_oxfer;
	u_char			*sc_obuf;
	u_int			 sc_obufsize;
	u_int			 sc_opkthdrlen;
	const struct ucom_methods *sc_methods;
	void			*sc_parent;
	int			 sc_portno;
	int			 sc_num;	/* the terminal */
	struct rwlock		 sc_lock;
	int			 sc_refcnt;
	int			 sc_open;
	int			 sc_reading;
	int			 sc_full;	/* the reader has no room */
};

int	ucom_match(struct device *, void *, void *);
void	ucom_attach(struct device *, struct device *, void *);
int	ucom_detach(struct device *, int);
static void ucom_readcb(struct usbd_xfer *, void *, usbd_status);
static void ucom_writecb(struct usbd_xfer *, void *, usbd_status);

struct cfdriver ucom_cd = {
	NULL, "ucom", DV_TTY
};

const struct cfattach ucom_ca = {
	sizeof(struct ucom_softc), ucom_match, ucom_attach, ucom_detach
};

int
ucom_match(struct device *parent, void *match, void *aux)
{
	return (1);
}

void
ucom_attach(struct device *parent, struct device *self, void *aux)
{
	struct ucom_softc *sc = (struct ucom_softc *)self;
	struct ucom_attach_args *uca = aux;

	sc->sc_uparent = uca->device;
	sc->sc_iface = uca->iface;
	sc->sc_bulkout_no = uca->bulkout;
	sc->sc_bulkin_no = uca->bulkin;
	sc->sc_ibufsize = uca->ibufsize;
	sc->sc_ibufsizepad = uca->ibufsizepad;
	sc->sc_obufsize = uca->obufsize;
	sc->sc_opkthdrlen = uca->opkthdrlen;
	sc->sc_methods = uca->methods;
	sc->sc_parent = uca->arg;
	sc->sc_portno = uca->portno;
	sc->sc_num = -1;
	rw_init(&sc->sc_lock, "ucomlk");

	/* (one that is an HID device has no pipes of its own) */
	if (sc->sc_bulkin_no == -1 || sc->sc_bulkout_no == -1 ||
	    sc->sc_obufsize == 0) {
		printf(": not supported\n");
		return;
	}
	sc->sc_num = freetnu_tty_new(sc, freetnu_usb_uid(sc->sc_uparent),
	    sc->sc_iface->idesc->bInterfaceNumber, max(sc->sc_portno, 0),
	    strcmp(parent->dv_cfdata->cf_driver->cd_name, "umodem") == 0);
	if (uca->info != NULL)
		printf(", %s", uca->info);
	printf("\n");
}

/* Is the device there? Then it stays until ucom_leave(). */
static int
ucom_enter(struct ucom_softc *sc)
{
	if (usbd_is_dying(sc->sc_uparent) ||
	    !ISSET(sc->sc_dev.dv_flags, DVF_ACTIVE))
		return (EIO);
	sc->sc_refcnt++;
	return (0);
}

static void
ucom_leave(struct ucom_softc *sc)
{
	if (--sc->sc_refcnt < 0)
		usb_detach_wakeup(&sc->sc_dev);
}

static void
ucom_cleanup(struct ucom_softc *sc)
{
	sc->sc_open = sc->sc_reading = 0;
	if (sc->sc_bulkin_pipe != NULL)
		usbd_close_pipe(sc->sc_bulkin_pipe);
	if (sc->sc_bulkout_pipe != NULL)
		usbd_close_pipe(sc->sc_bulkout_pipe);
	sc->sc_bulkin_pipe = sc->sc_bulkout_pipe = NULL;
	/* the buffers go with them */
	if (sc->sc_ixfer != NULL)
		usbd_free_xfer(sc->sc_ixfer);
	if (sc->sc_oxfer != NULL)
		usbd_free_xfer(sc->sc_oxfer);
	sc->sc_ixfer = sc->sc_oxfer = NULL;
	sc->sc_ibuf = sc->sc_obuf = NULL;
}

int
ucom_detach(struct device *self, int flags)
{
	struct ucom_softc *sc = (struct ucom_softc *)self;

	/* whoever is in the middle of something gets an error and leaves */
	if (sc->sc_bulkin_pipe != NULL)
		usbd_abort_pipe(sc->sc_bulkin_pipe);
	if (sc->sc_bulkout_pipe != NULL)
		usbd_abort_pipe(sc->sc_bulkout_pipe);
	if (sc->sc_num >= 0)
		freetnu_tty_gone(sc->sc_num);
	if (--sc->sc_refcnt >= 0)
		usb_detach_wait(&sc->sc_dev);
	ucom_cleanup(sc);
	return (0);
}

static void
ucom_startread(struct ucom_softc *sc)
{
	if (sc->sc_reading || sc->sc_full || sc->sc_bulkin_pipe == NULL ||
	    sc->sc_ixfer == NULL || usbd_is_dying(sc->sc_uparent))
		return;
	sc->sc_reading = 1;
	usbd_setup_xfer(sc->sc_ixfer, sc->sc_bulkin_pipe, sc, sc->sc_ibuf,
	    sc->sc_ibufsize, USBD_SHORT_XFER_OK | USBD_NO_COPY,
	    USBD_NO_TIMEOUT, ucom_readcb);
	if (usbd_transfer(sc->sc_ixfer) != USBD_IN_PROGRESS)
		sc->sc_reading = 0;
}

static void
ucom_readcb(struct usbd_xfer *xfer, void *p, usbd_status status)
{
	struct ucom_softc *sc = p;
	uint32_t cc;
	u_char *cp;

	sc->sc_reading = 0;
	if (status == USBD_CANCELLED || status == USBD_IOERROR ||
	    usbd_is_dying(sc->sc_uparent))
		return;
	if (status) {
		if (status == USBD_STALLED)
			usbd_clear_endpoint_stall_async(sc->sc_bulkin_pipe);
	} else {
		usbd_get_xfer_status(xfer, NULL, (void *)&cp, &cc, NULL);
		if (sc->sc_methods->ucom_read != NULL)
			sc->sc_methods->ucom_read(sc->sc_parent,
			    sc->sc_portno, &cp, &cc);
		if (cc > 0 && !freetnu_tty_input(sc->sc_num, cp, cc))
			sc->sc_full = 1;
	}
	ucom_startread(sc);
}

static void
ucom_writecb(struct usbd_xfer *xfer, void *p, usbd_status status)
{
	struct ucom_softc *sc = p;

	if (status == USBD_CANCELLED || usbd_is_dying(sc->sc_uparent))
		return;
	if (status == USBD_STALLED)
		usbd_clear_endpoint_stall_async(sc->sc_bulkout_pipe);
	freetnu_tty_sent(sc->sc_num);
}

/* A wire changed: called by the drivers, also from their interrupts. */
void
ucom_status_change(struct ucom_softc *sc)
{
	u_char lsr = 0, msr = UMSR_DCD | UMSR_DSR | UMSR_CTS;

	if (sc->sc_num < 0)
		return;
	if (sc->sc_methods->ucom_get_status != NULL)
		sc->sc_methods->ucom_get_status(sc->sc_parent, sc->sc_portno,
		    &lsr, &msr);
	freetnu_tty_status(sc->sc_num, lsr, msr);
}

/* ---- called by the terminal, where it may sleep ---- */

int
freetnu_ucom_open(struct ucom_softc *sc)
{
	int error;

	if ((error = ucom_enter(sc)) != 0)
		return (error);
	rw_enter_write(&sc->sc_lock);
	if (sc->sc_open)
		goto out;
	error = EIO;
	if (usbd_open_pipe(sc->sc_iface, sc->sc_bulkin_no, 0,
	    &sc->sc_bulkin_pipe) != 0 ||
	    usbd_open_pipe(sc->sc_iface, sc->sc_bulkout_no,
	    USBD_EXCLUSIVE_USE, &sc->sc_bulkout_pipe) != 0)
		goto out;
	error = ENOMEM;
	if ((sc->sc_ixfer = usbd_alloc_xfer(sc->sc_uparent)) == NULL ||
	    (sc->sc_oxfer = usbd_alloc_xfer(sc->sc_uparent)) == NULL)
		goto out;
	sc->sc_ibuf = usbd_alloc_buffer(sc->sc_ixfer, sc->sc_ibufsizepad);
	sc->sc_obuf = usbd_alloc_buffer(sc->sc_oxfer,
	    sc->sc_obufsize + sc->sc_opkthdrlen);
	if (sc->sc_ibuf == NULL || sc->sc_obuf == NULL)
		goto out;
	error = 0;
	if (sc->sc_methods->ucom_open != NULL)
		error = sc->sc_methods->ucom_open(sc->sc_parent,
		    sc->sc_portno);
	if (error)
		goto out;
	sc->sc_open = 1;
	sc->sc_full = 0;
	ucom_status_change(sc);
	ucom_startread(sc);
out:
	if (error)
		ucom_cleanup(sc);
	rw_exit_write(&sc->sc_lock);
	ucom_leave(sc);
	return (error);
}

void
freetnu_ucom_close(struct ucom_softc *sc)
{
	if (ucom_enter(sc) != 0)
		return;
	rw_enter_write(&sc->sc_lock);
	if (sc->sc_open) {
		ucom_cleanup(sc);
		if (sc->sc_methods->ucom_close != NULL)
			sc->sc_methods->ucom_close(sc->sc_parent,
			    sc->sc_portno);
	}
	rw_exit_write(&sc->sc_lock);
	ucom_leave(sc);
}

/* parity: 0 none, 1 odd, 2 even */
int
freetnu_ucom_param(struct ucom_softc *sc, uint32_t speed, int bits, int stop,
    int parity, int wires)
{
	struct termios t;
	int error;

	if ((error = ucom_enter(sc)) != 0)
		return (error);
	memset(&t, 0, sizeof(t));
	t.c_ispeed = t.c_ospeed = speed;
	t.c_cflag = CREAD | HUPCL | CLOCAL;
	SET(t.c_cflag, bits == 5 ? CS5 : bits == 6 ? CS6 : bits == 7 ? CS7 :
	    CS8);
	if (stop == 2)
		SET(t.c_cflag, CSTOPB);
	if (parity)
		SET(t.c_cflag, parity == 1 ? PARENB | PARODD : PARENB);
	if (wires)
		SET(t.c_cflag, CRTSCTS);
	rw_enter_write(&sc->sc_lock);
	if (sc->sc_open && sc->sc_methods->ucom_param != NULL)
		error = sc->sc_methods->ucom_param(sc->sc_parent,
		    sc->sc_portno, &t);
	rw_exit_write(&sc->sc_lock);
	ucom_leave(sc);
	return (error);
}

/* what: 1 DTR, 2 RTS, 3 break */
void
freetnu_ucom_set(struct ucom_softc *sc, int what, int on)
{
	if (sc->sc_methods->ucom_set == NULL || ucom_enter(sc) != 0)
		return;
	rw_enter_write(&sc->sc_lock);
	if (sc->sc_open)
		sc->sc_methods->ucom_set(sc->sc_parent, sc->sc_portno, what,
		    on);
	rw_exit_write(&sc->sc_lock);
	ucom_leave(sc);
}

/* ---- and these from everywhere ---- */

int
freetnu_ucom_room(struct ucom_softc *sc)
{
	return (sc->sc_obufsize);
}

/* False: it cannot be sent, and freetnu_tty_sent() will not come. */
int
freetnu_ucom_write(struct ucom_softc *sc, u_char *p, uint32_t len)
{
	if (!sc->sc_open || sc->sc_bulkout_pipe == NULL ||
	    usbd_is_dying(sc->sc_uparent))
		return (0);
	if (sc->sc_methods->ucom_write != NULL)
		sc->sc_methods->ucom_write(sc->sc_parent, sc->sc_portno,
		    sc->sc_obuf, p, &len);
	else
		memcpy(sc->sc_obuf, p, len);
	usbd_setup_xfer(sc->sc_oxfer, sc->sc_bulkout_pipe, sc, sc->sc_obuf,
	    len, USBD_NO_COPY, USBD_NO_TIMEOUT, ucom_writecb);
	return (usbd_transfer(sc->sc_oxfer) == USBD_IN_PROGRESS);
}

void
freetnu_ucom_more(struct ucom_softc *sc)
{
	sc->sc_full = 0;
	if (sc->sc_open)
		ucom_startread(sc);
}

/* ---- for the drivers above ---- */

int
ucomprint(void *aux, const char *pnp)
{
	struct ucom_attach_args *uca = aux;

	if (pnp)
		printf("ucom at %s", pnp);
	if (uca->portno != UCOM_UNK_PORTNO)
		printf(" portno %d", uca->portno);
	return (UNCONF);
}

int
ucomsubmatch(struct device *parent, void *match, void *aux)
{
	struct ucom_attach_args *uca = aux;
	struct cfdata *cf = match;

	if (uca->portno != UCOM_UNK_PORTNO &&
	    cf->ucomcf_portno != UCOM_UNK_PORTNO &&
	    cf->ucomcf_portno != uca->portno)
		return (0);
	return ((*cf->cf_attach->ca_match)(parent, cf, aux));
}
