/*
 * Copyright (c) 2026 The FreeTNU project
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE AUTHOR AND CONTRIBUTORS ``AS IS'' AND
 * ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED.  IN NO EVENT SHALL THE AUTHOR OR CONTRIBUTORS BE LIABLE
 * FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
 * DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS
 * OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
 * HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
 * LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY
 * OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
 * SUCH DAMAGE.
 */

/*
 * WCH CH9200: the 10/100 Ethernet of the cheapest USB adapters.
 *
 * Its registers are 16 bits wide and read and written by two vendor requests:
 * those of the PHY at twice their number, the MAC's from 64 on.  A frame goes
 * out behind 64 bytes that say its length twice; one that comes in is followed
 * by 64 bytes, of which the first two of the last 16 say its length.
 */
#include "bpfilter.h"

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/sockio.h>
#include <sys/mbuf.h>
#include <sys/device.h>
#include <sys/timeout.h>

#include <net/if.h>
#include <net/if_media.h>
#if NBPFILTER > 0
#include <net/bpf.h>
#endif
#include <netinet/in.h>
#include <netinet/if_ether.h>

#include <dev/mii/mii.h>
#include <dev/usb/usb.h>
#include <dev/usb/usbdi.h>
#include <dev/usb/usbdi_util.h>
#include <dev/usb/usbdevs.h>

#define UCHE_VENDOR		0x1a86
#define UCHE_PRODUCT		0xe092

#define UCHE_READ		0x0e
#define UCHE_WRITE		0x0f

#define UCHE_PHY(r)		((r) * 2)
#define UCHE_CTRL		64
#define  UCHE_CTRL_ON		0x0d5f	/* RX, TX, CRC, padding, broadcast, all */
#define UCHE_LLADDR		74	/* three words, the last byte first */
#define UCHE_THRESHOLD		88
#define UCHE_FIFO		90
#define UCHE_PAUSE		92
#define UCHE_FLOW		94
#define UCHE_254		254	/* nobody says what it is */

#define UCHE_HDR		64
#define UCHE_TAIL		64
#define UCHE_RX_BUFSZ		(24 * 64 + 16 + UCHE_TAIL)
#define UCHE_TX_BUFSZ		(UCHE_HDR + ETHER_MAX_LEN + 1)
#define UCHE_RX_N		4
#define UCHE_TX_N		4

struct uche_softc {
	struct device		 sc_dev;
	struct arpcom		 sc_ac;
	struct ifmedia		 sc_media;
	struct usbd_device	*sc_udev;
	struct usbd_interface	*sc_iface;
	int			 sc_attached;
	uint64_t		 sc_active;
	int			 sc_rx_ep, sc_tx_ep, sc_tx_mps;
	struct usbd_pipe	*sc_rx_pipe, *sc_tx_pipe;
	struct uche_xfer {
		struct uche_softc *sc;
		struct usbd_xfer *xfer;
		uint8_t		*buf;
		int		 busy;
	}			 sc_rx[UCHE_RX_N], sc_tx[UCHE_TX_N];
	struct usb_task		 sc_task;
	struct timeout		 sc_tick;
	struct timeval		 sc_notice;
};

#define DEVNAME(sc)	((sc)->sc_dev.dv_xname)

int	uche_match(struct device *, void *, void *);
void	uche_attach(struct device *, struct device *, void *);
int	uche_detach(struct device *, int);
int	uche_ioctl(struct ifnet *, u_long, caddr_t);
int	uche_media_change(struct ifnet *);
void	uche_media_status(struct ifnet *, struct ifmediareq *);
void	uche_init(struct uche_softc *);
void	uche_stop(struct uche_softc *);
void	uche_start(struct ifnet *);
void	uche_watchdog(struct ifnet *);
void	uche_tick(void *);
void	uche_link(void *);
void	uche_receive(struct uche_xfer *);
void	uche_rxeof(struct usbd_xfer *, void *, usbd_status);
void	uche_txeof(struct usbd_xfer *, void *, usbd_status);

struct cfdriver uche_cd = {
	NULL, "uche", DV_IFNET
};

const struct cfattach uche_ca = {
	sizeof(struct uche_softc), uche_match, uche_attach, uche_detach
};

int
uche_match(struct device *parent, void *match, void *aux)
{
	struct usb_attach_arg *uaa = aux;

	if (uaa->iface == NULL || uaa->configno != 1 ||
	    uaa->vendor != UCHE_VENDOR || uaa->product != UCHE_PRODUCT)
		return (UMATCH_NONE);
	return (UMATCH_VENDOR_PRODUCT_CONF_IFACE);
}

static int
uche_reg(struct uche_softc *sc, int reg, uint16_t *val, int write)
{
	usb_device_request_t req;
	uWord w;

	req.bmRequestType = write ? UT_WRITE_VENDOR_OTHER : UT_READ_VENDOR_OTHER;
	req.bRequest = write ? UCHE_WRITE : UCHE_READ;
	USETW(req.wValue, 0);
	USETW(req.wIndex, reg);
	USETW(req.wLength, sizeof(w));
	USETW(w, *val);
	if (usbd_do_request(sc->sc_udev, &req, w))
		return (EIO);
	if (!write)
		*val = UGETW(w);
	return (0);
}

static int
uche_write(struct uche_softc *sc, int reg, uint16_t val)
{
	return (uche_reg(sc, reg, &val, 1));
}

static int
uche_setup(struct uche_softc *sc)
{
	return (uche_write(sc, UCHE_THRESHOLD, 0x0f01) ||
	    uche_write(sc, UCHE_FIFO, 0x90a0) ||
	    uche_write(sc, UCHE_PAUSE, 0x0030) ||
	    uche_write(sc, UCHE_FLOW, 0xd817) ||
	    uche_write(sc, UCHE_254, 0x0001) ||
	    uche_write(sc, UCHE_CTRL, UCHE_CTRL_ON));
}

void
uche_attach(struct device *parent, struct device *self, void *aux)
{
	struct uche_softc *sc = (struct uche_softc *)self;
	struct usb_attach_arg *uaa = aux;
	struct ifnet *ifp = &sc->sc_ac.ac_if;
	usb_interface_descriptor_t *id;
	usb_endpoint_descriptor_t *ed;
	uint8_t *ea = sc->sc_ac.ac_enaddr;
	uint16_t w;
	int i, s;

	sc->sc_udev = uaa->device;
	sc->sc_iface = uaa->iface;
	id = usbd_get_interface_descriptor(sc->sc_iface);
	usb_init_task(&sc->sc_task, uche_link, sc, USB_TASK_TYPE_GENERIC);
	timeout_set(&sc->sc_tick, uche_tick, sc);

	sc->sc_rx_ep = sc->sc_tx_ep = -1;
	for (i = 0; i < id->bNumEndpoints; i++) {
		ed = usbd_interface2endpoint_descriptor(sc->sc_iface, i);
		if (ed == NULL || UE_GET_XFERTYPE(ed->bmAttributes) != UE_BULK)
			continue;
		if (UE_GET_DIR(ed->bEndpointAddress) == UE_DIR_IN)
			sc->sc_rx_ep = ed->bEndpointAddress;
		else {
			sc->sc_tx_ep = ed->bEndpointAddress;
			sc->sc_tx_mps = UGETW(ed->wMaxPacketSize);
		}
	}
	if (sc->sc_rx_ep == -1 || sc->sc_tx_ep == -1 || sc->sc_tx_mps == 0) {
		printf("%s: missing endpoint\n", DEVNAME(sc));
		return;
	}
	for (i = 0; i < 3; i++) {
		if (uche_reg(sc, UCHE_LLADDR + i * 2, &w, 0)) {
			printf("%s: it does not say its address\n",
			    DEVNAME(sc));
			return;
		}
		ea[5 - i * 2] = w;
		ea[4 - i * 2] = w >> 8;
	}
	if (ETHER_IS_MULTICAST(ea) || ETHER_IS_ANYADDR(ea))
		ether_fakeaddr(ifp);
	if (uche_write(sc, UCHE_PHY(MII_BMCR), BMCR_AUTOEN | BMCR_STARTNEG) ||
	    uche_setup(sc)) {
		printf("%s: could not be set up\n", DEVNAME(sc));
		return;
	}
	printf("%s: CH9200, address %s\n", DEVNAME(sc), ether_sprintf(ea));

	s = splnet();
	strlcpy(ifp->if_xname, DEVNAME(sc), IFNAMSIZ);
	ifp->if_softc = sc;
	ifp->if_flags = IFF_BROADCAST | IFF_SIMPLEX | IFF_MULTICAST;
	ifp->if_start = uche_start;
	ifp->if_ioctl = uche_ioctl;
	ifp->if_watchdog = uche_watchdog;
	ifp->if_link_state = LINK_STATE_DOWN;
	ifmedia_init(&sc->sc_media, 0, uche_media_change, uche_media_status);
	ifmedia_add(&sc->sc_media, IFM_ETHER | IFM_AUTO, 0, NULL);
	ifmedia_set(&sc->sc_media, IFM_ETHER | IFM_AUTO);
	sc->sc_active = IFM_ETHER | IFM_NONE;
	if_attach(ifp);
	ether_ifattach(ifp);
	sc->sc_attached = 1;
	splx(s);

	timeout_add_msec(&sc->sc_tick, 100);
}

int
uche_detach(struct device *self, int flags)
{
	struct uche_softc *sc = (struct uche_softc *)self;
	struct ifnet *ifp = &sc->sc_ac.ac_if;
	int s;

	if (!sc->sc_attached)
		return (0);
	timeout_del(&sc->sc_tick);
	usb_rem_wait_task(sc->sc_udev, &sc->sc_task);
	timeout_del(&sc->sc_tick);
	s = splusb();
	sc->sc_attached = 0;
	uche_stop(sc);
	ifmedia_delete_instance(&sc->sc_media, IFM_INST_ANY);
	ether_ifdetach(ifp);
	if_detach(ifp);
	splx(s);
	return (0);
}

/* ---- the cable ---- */

void
uche_tick(void *arg)
{
	struct uche_softc *sc = arg;

	if (!usbd_is_dying(sc->sc_udev))
		usb_add_task(sc->sc_udev, &sc->sc_task);
}

void
uche_link(void *arg)
{
	struct uche_softc *sc = arg;
	struct ifnet *ifp = &sc->sc_ac.ac_if;
	uint16_t bmsr, adv, lpa;
	uint64_t active = IFM_ETHER | IFM_NONE;
	int link = LINK_STATE_DOWN, s;

	if (usbd_is_dying(sc->sc_udev))
		return;
	/* (twice: the bit stays off until read, once the link was lost) */
	if (uche_reg(sc, UCHE_PHY(MII_BMSR), &bmsr, 0) == 0 &&
	    uche_reg(sc, UCHE_PHY(MII_BMSR), &bmsr, 0) == 0 &&
	    uche_reg(sc, UCHE_PHY(MII_ANAR), &adv, 0) == 0 &&
	    uche_reg(sc, UCHE_PHY(MII_ANLPAR), &lpa, 0) == 0) {
		if (bmsr & BMSR_LINK) {
			lpa &= adv;
			link = lpa & (ANLPAR_TX_FD | ANLPAR_10_FD) ?
			    LINK_STATE_FULL_DUPLEX : LINK_STATE_HALF_DUPLEX;
			if (lpa & ANLPAR_TX_FD)
				active = IFM_ETHER | IFM_100_TX | IFM_FDX;
			else if (lpa & ANLPAR_TX)
				active = IFM_ETHER | IFM_100_TX | IFM_HDX;
			else if (lpa & ANLPAR_10_FD)
				active = IFM_ETHER | IFM_10_T | IFM_FDX;
			else
				active = IFM_ETHER | IFM_10_T | IFM_HDX;
		}
		s = splnet();
		if (sc->sc_attached && (ifp->if_link_state != link ||
		    sc->sc_active != active)) {
			sc->sc_active = active;
			ifp->if_baudrate = ifmedia_baudrate(active);
			ifp->if_link_state = link;
			if_link_state_change(ifp);
			if (LINK_STATE_IS_UP(link))
				uche_start(ifp);
		}
		splx(s);
	}
	if (!usbd_is_dying(sc->sc_udev))
		timeout_add_sec(&sc->sc_tick, 1);
}

int
uche_media_change(struct ifnet *ifp)
{
	return (0);
}

void
uche_media_status(struct ifnet *ifp, struct ifmediareq *ifmr)
{
	struct uche_softc *sc = ifp->if_softc;

	ifmr->ifm_active = sc->sc_active;
	ifmr->ifm_status = IFM_AVALID;
	if (LINK_STATE_IS_UP(ifp->if_link_state))
		ifmr->ifm_status |= IFM_ACTIVE;
}

/* ---- on, off ---- */

void
uche_init(struct uche_softc *sc)
{
	struct ifnet *ifp = &sc->sc_ac.ac_if;
	struct uche_xfer *x;
	int i;

	splassert(IPL_NET);
	uche_stop(sc);
	if (usbd_open_pipe(sc->sc_iface, sc->sc_rx_ep, USBD_EXCLUSIVE_USE,
	    &sc->sc_rx_pipe) || usbd_open_pipe(sc->sc_iface, sc->sc_tx_ep,
	    USBD_EXCLUSIVE_USE, &sc->sc_tx_pipe)) {
		printf("%s: could not open its pipes\n", DEVNAME(sc));
		goto fail;
	}
	for (i = 0; i < UCHE_RX_N + UCHE_TX_N; i++) {
		x = i < UCHE_RX_N ? &sc->sc_rx[i] : &sc->sc_tx[i - UCHE_RX_N];
		x->sc = sc;
		x->busy = 0;
		if ((x->xfer = usbd_alloc_xfer(sc->sc_udev)) == NULL ||
		    (x->buf = usbd_alloc_buffer(x->xfer, i < UCHE_RX_N ?
		    UCHE_RX_BUFSZ : UCHE_TX_BUFSZ)) == NULL) {
			printf("%s: no memory\n", DEVNAME(sc));
			goto fail;
		}
	}
	ifp->if_flags |= IFF_RUNNING;
	ifq_clr_oactive(&ifp->if_snd);
	for (i = 0; i < UCHE_RX_N; i++)
		uche_receive(&sc->sc_rx[i]);
	return;
fail:
	uche_stop(sc);
}

void
uche_stop(struct uche_softc *sc)
{
	struct ifnet *ifp = &sc->sc_ac.ac_if;
	struct uche_xfer *x;
	int i;

	ifp->if_timer = 0;
	ifp->if_flags &= ~IFF_RUNNING;
	ifq_clr_oactive(&ifp->if_snd);
	if (sc->sc_rx_pipe != NULL)
		usbd_close_pipe(sc->sc_rx_pipe);
	if (sc->sc_tx_pipe != NULL)
		usbd_close_pipe(sc->sc_tx_pipe);
	sc->sc_rx_pipe = sc->sc_tx_pipe = NULL;
	for (i = 0; i < UCHE_RX_N + UCHE_TX_N; i++) {
		x = i < UCHE_RX_N ? &sc->sc_rx[i] : &sc->sc_tx[i - UCHE_RX_N];
		if (x->xfer != NULL)
			usbd_free_xfer(x->xfer);
		x->xfer = NULL;
		x->buf = NULL;
	}
}

int
uche_ioctl(struct ifnet *ifp, u_long cmd, caddr_t data)
{
	struct uche_softc *sc = ifp->if_softc;
	int s, error = 0;

	if (usbd_is_dying(sc->sc_udev))
		return (ENXIO);
	s = splnet();
	switch (cmd) {
	case SIOCSIFADDR:
		ifp->if_flags |= IFF_UP;
		if (!(ifp->if_flags & IFF_RUNNING))
			uche_init(sc);
		break;
	case SIOCSIFFLAGS:
		if ((ifp->if_flags & IFF_UP) && !(ifp->if_flags & IFF_RUNNING))
			uche_init(sc);
		else if (!(ifp->if_flags & IFF_UP) &&
		    (ifp->if_flags & IFF_RUNNING))
			uche_stop(sc);
		break;
	case SIOCSIFMEDIA:
	case SIOCGIFMEDIA:
		error = ifmedia_ioctl(ifp, (struct ifreq *)data, &sc->sc_media,
		    cmd);
		break;
	default:
		error = ether_ioctl(ifp, &sc->sc_ac, cmd, data);
	}
	/* (it passes on every frame: there are no filters to change) */
	if (error == ENETRESET)
		error = 0;
	splx(s);
	return (error);
}

/* ---- frames ---- */

void
uche_start(struct ifnet *ifp)
{
	struct uche_softc *sc = ifp->if_softc;
	struct uche_xfer *x;
	struct mbuf *m;
	int i, len;

	if (!(ifp->if_flags & IFF_RUNNING) ||
	    !LINK_STATE_IS_UP(ifp->if_link_state) ||
	    usbd_is_dying(sc->sc_udev))
		return;
	for (;;) {
		for (i = 0; i < UCHE_TX_N && sc->sc_tx[i].busy; i++)
			;
		if (i == UCHE_TX_N) {
			ifq_set_oactive(&ifp->if_snd);
			return;
		}
		if ((m = ifq_dequeue(&ifp->if_snd)) == NULL)
			return;
		x = &sc->sc_tx[i];
		len = m->m_pkthdr.len;
		if (len > ETHER_MAX_LEN) {
			ifp->if_oerrors++;
			m_freem(m);
			continue;
		}
#if NBPFILTER > 0
		if (ifp->if_bpf)
			bpf_mtap(ifp->if_bpf, m, BPF_DIRECTION_OUT);
#endif
		memset(x->buf, 0, UCHE_HDR);
		m_copydata(m, 0, len, x->buf + UCHE_HDR);
		m_freem(m);
		len += UCHE_HDR;
		/* the end of a frame is a short packet */
		if (len % sc->sc_tx_mps == 0)
			x->buf[len++] = 0;
		x->buf[0] = x->buf[48] = len;
		x->buf[1] = x->buf[49] = len >> 8;
		x->buf[3] = x->buf[51] = 0x80;
		x->busy = 1;
		usbd_setup_xfer(x->xfer, sc->sc_tx_pipe, x, x->buf, len,
		    USBD_NO_COPY, 10000, uche_txeof);
		if (usbd_transfer(x->xfer) != USBD_IN_PROGRESS) {
			x->busy = 0;
			ifp->if_oerrors++;
			return;
		}
		ifp->if_timer = 15;
	}
}

void
uche_txeof(struct usbd_xfer *xfer, void *priv, usbd_status status)
{
	struct uche_xfer *x = priv;
	struct uche_softc *sc = x->sc;
	struct ifnet *ifp = &sc->sc_ac.ac_if;
	int s;

	if (usbd_is_dying(sc->sc_udev))
		return;
	s = splnet();
	x->busy = 0;
	if (status != USBD_NORMAL_COMPLETION) {
		if (status == USBD_NOT_STARTED || status == USBD_CANCELLED) {
			splx(s);
			return;
		}
		ifp->if_oerrors++;
		if (status == USBD_STALLED)
			usbd_clear_endpoint_stall_async(sc->sc_tx_pipe);
	}
	ifp->if_timer = 0;
	ifq_clr_oactive(&ifp->if_snd);
	uche_start(ifp);
	splx(s);
}

void
uche_watchdog(struct ifnet *ifp)
{
	ifp->if_oerrors++;
	printf("%s: watchdog timeout\n", ifp->if_xname);
}

void
uche_receive(struct uche_xfer *x)
{
	usbd_setup_xfer(x->xfer, x->sc->sc_rx_pipe, x, x->buf, UCHE_RX_BUFSZ,
	    USBD_SHORT_XFER_OK | USBD_NO_COPY, USBD_NO_TIMEOUT, uche_rxeof);
	usbd_transfer(x->xfer);
}

void
uche_rxeof(struct usbd_xfer *xfer, void *priv, usbd_status status)
{
	struct uche_xfer *x = priv;
	struct uche_softc *sc = x->sc;
	struct ifnet *ifp = &sc->sc_ac.ac_if;
	struct mbuf_list ml = MBUF_LIST_INITIALIZER();
	struct mbuf *m;
	uint32_t got, len;
	int s;

	if (usbd_is_dying(sc->sc_udev) || !(ifp->if_flags & IFF_RUNNING))
		return;
	if (status != USBD_NORMAL_COMPLETION) {
		if (status == USBD_NOT_STARTED || status == USBD_CANCELLED)
			return;
		if (usbd_ratecheck(&sc->sc_notice))
			printf("%s: receiving: %s\n", DEVNAME(sc),
			    usbd_errstr(status));
		ifp->if_ierrors++;
		if (status == USBD_STALLED)
			usbd_clear_endpoint_stall_async(sc->sc_rx_pipe);
		else if (status == USBD_IOERROR)
			return;		/* it is gone, or will be */
		goto again;
	}
	usbd_get_xfer_status(xfer, NULL, NULL, &got, NULL);
	if (got == 0)
		goto again;
	len = got < UCHE_TAIL ? 0 : x->buf[got - 16] | x->buf[got - 15] << 8;
	if (len < ETHER_HDR_LEN || len > got || len > ETHER_MAX_LEN) {
		ifp->if_ierrors++;
		goto again;
	}
	if ((m = m_devget(x->buf, len, ETHER_ALIGN)) == NULL) {
		ifp->if_iqdrops++;
		goto again;
	}
	ml_enqueue(&ml, m);
	s = splnet();
	if_input(ifp, &ml);
	splx(s);
	if (!(ifp->if_flags & IFF_RUNNING) || x->xfer == NULL)
		return;
again:
	uche_receive(x);
}
