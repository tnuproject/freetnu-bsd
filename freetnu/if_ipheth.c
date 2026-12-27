/*
 * Copyright (c) 2026 The FreeTNU project
 * Copyright (c) 2010 Hans Petter Selasky. All rights reserved.
 * Copyright (c) 2009 Diego Giagio. All rights reserved.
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
 * The personal hotspot of iPhones and iPads over the cable. The protocol is
 * the one FreeBSD's ipheth(4) speaks, which this is made after: an interface
 * of Apple's own with two bulk endpoints in its alternate setting 1, and three
 * requests: the address, whether the hotspot is on, and frames packed as in
 * CDC NCM (phones before iOS 16 do not know this one: they send each frame by
 * itself behind two bytes).
 *
 * The phone says that the hotspot is on only to a computer it trusts: that is
 * agreed on by usbmuxd(8), over another interface.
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

#include <dev/usb/usb.h>
#include <dev/usb/usbdi.h>
#include <dev/usb/usbdi_util.h>
#include <dev/usb/usbdevs.h>
#include <dev/usb/usbcdc.h>

#define IPHETH_SUBCLASS		0xfd
#define IPHETH_PROTO		1
#define IPHETH_ALT		1

#define IPHETH_GET_MACADDR	0x00
#define IPHETH_ENABLE_NCM	0x04
#define IPHETH_CARRIER		0x45
#define IPHETH_CARRIER_ON	4

#define IPHETH_PAD		2	/* before each frame, without NCM */
#define IPHETH_TX_BUFSZ		(ETHER_MAX_LEN + 2)
#define IPHETH_RX_BUFSZ		2048
#define IPHETH_RX_BUFSZ_NCM	65536
#define IPHETH_RX_N		2
#define IPHETH_TX_N		4

struct ipheth_softc {
	struct device		 sc_dev;
	struct arpcom		 sc_ac;
	struct ifmedia		 sc_media;
	struct usbd_device	*sc_udev;
	struct usbd_interface	*sc_iface;
	int			 sc_ifaceno, sc_attached, sc_ncm;
	int			 sc_rx_ep, sc_tx_ep, sc_tx_mps;
	struct usbd_pipe	*sc_rx_pipe, *sc_tx_pipe;
	struct ipheth_xfer {
		struct ipheth_softc *sc;
		struct usbd_xfer *xfer;
		uint8_t		*buf;
		int		 busy;
	}			 sc_rx[IPHETH_RX_N], sc_tx[IPHETH_TX_N];
	struct usb_task		 sc_task;
	struct timeout		 sc_tick;
	struct timeval		 sc_notice;
};

#define DEVNAME(sc)	((sc)->sc_dev.dv_xname)

int	ipheth_match(struct device *, void *, void *);
void	ipheth_attach(struct device *, struct device *, void *);
int	ipheth_detach(struct device *, int);
int	ipheth_ioctl(struct ifnet *, u_long, caddr_t);
int	ipheth_media_change(struct ifnet *);
void	ipheth_media_status(struct ifnet *, struct ifmediareq *);
void	ipheth_init(struct ipheth_softc *);
void	ipheth_stop(struct ipheth_softc *);
void	ipheth_start(struct ifnet *);
void	ipheth_watchdog(struct ifnet *);
void	ipheth_tick(void *);
void	ipheth_carrier(void *);
void	ipheth_receive(struct ipheth_xfer *);
void	ipheth_rxeof(struct usbd_xfer *, void *, usbd_status);
void	ipheth_txeof(struct usbd_xfer *, void *, usbd_status);

struct cfdriver ipheth_cd = {
	NULL, "ipheth", DV_IFNET
};

const struct cfattach ipheth_ca = {
	sizeof(struct ipheth_softc), ipheth_match, ipheth_attach, ipheth_detach
};

int
ipheth_match(struct device *parent, void *match, void *aux)
{
	struct usb_attach_arg *uaa = aux;
	usb_interface_descriptor_t *id;

	if (uaa->iface == NULL || uaa->vendor != USB_VENDOR_APPLE)
		return (UMATCH_NONE);
	id = usbd_get_interface_descriptor(uaa->iface);
	if (id == NULL || id->bInterfaceClass != UICLASS_VENDOR ||
	    id->bInterfaceSubClass != IPHETH_SUBCLASS ||
	    id->bInterfaceProtocol != IPHETH_PROTO)
		return (UMATCH_NONE);
	return (UMATCH_VENDOR_IFACESUBCLASS_IFACEPROTO);
}

static usbd_status
ipheth_request(struct ipheth_softc *sc, int type, int what, void *buf, int len,
    int *got)
{
	usb_device_request_t req;
	usbd_status error;
	uint32_t n = 0;

	req.bmRequestType = type;
	req.bRequest = what;
	USETW(req.wValue, 0);
	USETW(req.wIndex, sc->sc_ifaceno);
	USETW(req.wLength, len);
	error = usbd_do_request_flags(sc->sc_udev, &req, buf,
	    len ? USBD_SHORT_XFER_OK : 0, &n, USBD_DEFAULT_TIMEOUT);
	if (got != NULL)
		*got = n;
	return (error);
}

void
ipheth_attach(struct device *parent, struct device *self, void *aux)
{
	struct ipheth_softc *sc = (struct ipheth_softc *)self;
	struct usb_attach_arg *uaa = aux;
	struct ifnet *ifp = &sc->sc_ac.ac_if;
	usb_interface_descriptor_t *id;
	usb_endpoint_descriptor_t *ed;
	uint8_t eaddr[ETHER_ADDR_LEN];
	int i, n, s;

	sc->sc_udev = uaa->device;
	sc->sc_iface = uaa->iface;
	id = usbd_get_interface_descriptor(sc->sc_iface);
	sc->sc_ifaceno = id->bInterfaceNumber;
	usb_init_task(&sc->sc_task, ipheth_carrier, sc, USB_TASK_TYPE_GENERIC);
	timeout_set(&sc->sc_tick, ipheth_tick, sc);

	if (usbd_set_interface(sc->sc_iface, IPHETH_ALT)) {
		printf("%s: no alternate setting %d\n", DEVNAME(sc), IPHETH_ALT);
		return;
	}
	id = usbd_get_interface_descriptor(sc->sc_iface);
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
	sc->sc_ncm = ipheth_request(sc, UT_WRITE_VENDOR_INTERFACE,
	    IPHETH_ENABLE_NCM, NULL, 0, NULL) == USBD_NORMAL_COMPLETION;
	if (ipheth_request(sc, UT_READ_VENDOR_DEVICE, IPHETH_GET_MACADDR, eaddr,
	    sizeof(eaddr), &n) || n != sizeof(eaddr)) {
		printf("%s: it does not say its address\n", DEVNAME(sc));
		return;
	}
	printf("%s: personal hotspot%s, address %s\n", DEVNAME(sc),
	    sc->sc_ncm ? ", NCM" : "", ether_sprintf(eaddr));

	s = splnet();
	memcpy(sc->sc_ac.ac_enaddr, eaddr, sizeof(eaddr));
	strlcpy(ifp->if_xname, DEVNAME(sc), IFNAMSIZ);
	ifp->if_softc = sc;
	ifp->if_flags = IFF_BROADCAST | IFF_SIMPLEX | IFF_MULTICAST;
	ifp->if_start = ipheth_start;
	ifp->if_ioctl = ipheth_ioctl;
	ifp->if_watchdog = ipheth_watchdog;
	ifp->if_link_state = LINK_STATE_DOWN;
	ifp->if_baudrate = IF_Mbps(480);
	ifmedia_init(&sc->sc_media, 0, ipheth_media_change, ipheth_media_status);
	ifmedia_add(&sc->sc_media, IFM_ETHER | IFM_AUTO, 0, NULL);
	ifmedia_set(&sc->sc_media, IFM_ETHER | IFM_AUTO);
	if_attach(ifp);
	ether_ifattach(ifp);
	sc->sc_attached = 1;
	splx(s);

	/* (whether it is on is asked with the interface down too) */
	timeout_add_msec(&sc->sc_tick, 100);
}

int
ipheth_detach(struct device *self, int flags)
{
	struct ipheth_softc *sc = (struct ipheth_softc *)self;
	struct ifnet *ifp = &sc->sc_ac.ac_if;
	int s;

	if (!sc->sc_attached)
		return (0);
	timeout_del(&sc->sc_tick);
	usb_rem_wait_task(sc->sc_udev, &sc->sc_task);
	timeout_del(&sc->sc_tick);
	s = splusb();
	sc->sc_attached = 0;
	ipheth_stop(sc);
	ifmedia_delete_instance(&sc->sc_media, IFM_INST_ANY);
	ether_ifdetach(ifp);
	if_detach(ifp);
	splx(s);
	return (0);
}

/* ---- is the hotspot on? ---- */

void
ipheth_tick(void *arg)
{
	struct ipheth_softc *sc = arg;

	if (!usbd_is_dying(sc->sc_udev))
		usb_add_task(sc->sc_udev, &sc->sc_task);
}

void
ipheth_carrier(void *arg)
{
	struct ipheth_softc *sc = arg;
	struct ifnet *ifp = &sc->sc_ac.ac_if;
	uint8_t buf[64];
	int n, s, link;

	if (usbd_is_dying(sc->sc_udev))
		return;
	memset(buf, 0, sizeof(buf));
	if (ipheth_request(sc, UT_READ_VENDOR_DEVICE, IPHETH_CARRIER, buf,
	    sizeof(buf), &n) == USBD_NORMAL_COMPLETION && n > 0) {
		/* old ones answer with one byte; of more, the second says it */
		link = buf[n > 1] == IPHETH_CARRIER_ON ? LINK_STATE_FULL_DUPLEX :
		    LINK_STATE_DOWN;
		s = splnet();
		if (sc->sc_attached && ifp->if_link_state != link) {
			ifp->if_link_state = link;
			if_link_state_change(ifp);
			if (LINK_STATE_IS_UP(link))
				ipheth_start(ifp);
		}
		splx(s);
	}
	if (!usbd_is_dying(sc->sc_udev))
		timeout_add_sec(&sc->sc_tick, 1);
}

int
ipheth_media_change(struct ifnet *ifp)
{
	return (0);
}

void
ipheth_media_status(struct ifnet *ifp, struct ifmediareq *ifmr)
{
	ifmr->ifm_active = IFM_ETHER | IFM_AUTO;
	ifmr->ifm_status = IFM_AVALID;
	if (LINK_STATE_IS_UP(ifp->if_link_state))
		ifmr->ifm_status |= IFM_ACTIVE;
}

/* ---- on, off ---- */

void
ipheth_init(struct ipheth_softc *sc)
{
	struct ifnet *ifp = &sc->sc_ac.ac_if;
	struct ipheth_xfer *x;
	int i, len = sc->sc_ncm ? IPHETH_RX_BUFSZ_NCM : IPHETH_RX_BUFSZ;

	splassert(IPL_NET);
	ipheth_stop(sc);
	if (usbd_open_pipe(sc->sc_iface, sc->sc_rx_ep, USBD_EXCLUSIVE_USE,
	    &sc->sc_rx_pipe) || usbd_open_pipe(sc->sc_iface, sc->sc_tx_ep,
	    USBD_EXCLUSIVE_USE, &sc->sc_tx_pipe)) {
		printf("%s: could not open its pipes\n", DEVNAME(sc));
		goto fail;
	}
	for (i = 0; i < IPHETH_RX_N + IPHETH_TX_N; i++) {
		x = i < IPHETH_RX_N ? &sc->sc_rx[i] : &sc->sc_tx[i - IPHETH_RX_N];
		x->sc = sc;
		x->busy = 0;
		if ((x->xfer = usbd_alloc_xfer(sc->sc_udev)) == NULL ||
		    (x->buf = usbd_alloc_buffer(x->xfer, i < IPHETH_RX_N ? len :
		    IPHETH_TX_BUFSZ)) == NULL) {
			printf("%s: no memory\n", DEVNAME(sc));
			goto fail;
		}
	}
	ifp->if_flags |= IFF_RUNNING;
	ifq_clr_oactive(&ifp->if_snd);
	for (i = 0; i < IPHETH_RX_N; i++)
		ipheth_receive(&sc->sc_rx[i]);
	return;
fail:
	ipheth_stop(sc);
}

void
ipheth_stop(struct ipheth_softc *sc)
{
	struct ifnet *ifp = &sc->sc_ac.ac_if;
	struct ipheth_xfer *x;
	int i;

	ifp->if_timer = 0;
	ifp->if_flags &= ~IFF_RUNNING;
	ifq_clr_oactive(&ifp->if_snd);
	if (sc->sc_rx_pipe != NULL)
		usbd_close_pipe(sc->sc_rx_pipe);
	if (sc->sc_tx_pipe != NULL)
		usbd_close_pipe(sc->sc_tx_pipe);
	sc->sc_rx_pipe = sc->sc_tx_pipe = NULL;
	for (i = 0; i < IPHETH_RX_N + IPHETH_TX_N; i++) {
		x = i < IPHETH_RX_N ? &sc->sc_rx[i] : &sc->sc_tx[i - IPHETH_RX_N];
		if (x->xfer != NULL)
			usbd_free_xfer(x->xfer);
		x->xfer = NULL;
		x->buf = NULL;
	}
}

int
ipheth_ioctl(struct ifnet *ifp, u_long cmd, caddr_t data)
{
	struct ipheth_softc *sc = ifp->if_softc;
	int s, error = 0;

	if (usbd_is_dying(sc->sc_udev))
		return (ENXIO);
	s = splnet();
	switch (cmd) {
	case SIOCSIFADDR:
		ifp->if_flags |= IFF_UP;
		if (!(ifp->if_flags & IFF_RUNNING))
			ipheth_init(sc);
		break;
	case SIOCSIFFLAGS:
		if ((ifp->if_flags & IFF_UP) && !(ifp->if_flags & IFF_RUNNING))
			ipheth_init(sc);
		else if (!(ifp->if_flags & IFF_UP) && (ifp->if_flags & IFF_RUNNING))
			ipheth_stop(sc);
		break;
	case SIOCSIFMEDIA:
	case SIOCGIFMEDIA:
		error = ifmedia_ioctl(ifp, (struct ifreq *)data, &sc->sc_media, cmd);
		break;
	default:
		error = ether_ioctl(ifp, &sc->sc_ac, cmd, data);
	}
	if (error == ENETRESET)
		error = 0;
	splx(s);
	return (error);
}

/* ---- frames ---- */

void
ipheth_start(struct ifnet *ifp)
{
	struct ipheth_softc *sc = ifp->if_softc;
	struct ipheth_xfer *x;
	struct mbuf *m;
	int i, len;

	if (!(ifp->if_flags & IFF_RUNNING) || !LINK_STATE_IS_UP(ifp->if_link_state) ||
	    usbd_is_dying(sc->sc_udev))
		return;
	for (;;) {
		for (i = 0; i < IPHETH_TX_N && sc->sc_tx[i].busy; i++)
			;
		if (i == IPHETH_TX_N) {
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
		m_copydata(m, 0, len, x->buf);
		m_freem(m);
		/* the end of a frame is a short packet */
		if (len % sc->sc_tx_mps == 0)
			x->buf[len++] = 0;
		x->busy = 1;
		usbd_setup_xfer(x->xfer, sc->sc_tx_pipe, x, x->buf, len,
		    USBD_NO_COPY, 10000, ipheth_txeof);
		if (usbd_transfer(x->xfer) != USBD_IN_PROGRESS) {
			x->busy = 0;
			ifp->if_oerrors++;
			return;
		}
		ifp->if_timer = 15;
	}
}

void
ipheth_txeof(struct usbd_xfer *xfer, void *priv, usbd_status status)
{
	struct ipheth_xfer *x = priv;
	struct ipheth_softc *sc = x->sc;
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
	ipheth_start(ifp);
	splx(s);
}

void
ipheth_watchdog(struct ifnet *ifp)
{
	ifp->if_oerrors++;
	printf("%s: the phone does not take what is sent\n", ifp->if_xname);
}

void
ipheth_receive(struct ipheth_xfer *x)
{
	usbd_setup_xfer(x->xfer, x->sc->sc_rx_pipe, x, x->buf, x->sc->sc_ncm ?
	    IPHETH_RX_BUFSZ_NCM : IPHETH_RX_BUFSZ, USBD_SHORT_XFER_OK |
	    USBD_NO_COPY, USBD_NO_TIMEOUT, ipheth_rxeof);
	usbd_transfer(x->xfer);
}

static void
ipheth_frame(struct ipheth_softc *sc, struct mbuf_list *ml, const uint8_t *p,
    uint32_t len)
{
	struct ifnet *ifp = &sc->sc_ac.ac_if;
	struct mbuf *m;

	if (len < ETHER_HDR_LEN || len > ETHER_MAX_LEN) {
		ifp->if_ierrors++;
		return;
	}
	m = m_devget((char *)p, len, ETHER_ALIGN);
	if (m == NULL) {
		ifp->if_iqdrops++;
		return;
	}
	ml_enqueue(ml, m);
}

/* Several frames, and a table of where they are. All of it is checked. */
static void
ipheth_ncm(struct ipheth_softc *sc, struct mbuf_list *ml, const uint8_t *p,
    uint32_t len)
{
	const struct ncm_header16 *h = (const void *)p;
	const struct ncm_pointer16 *t;
	const struct ncm_pointer16_dgram *d;
	uint32_t at, size, i, n, tables;

	if (len < sizeof(*h) || UGETDW(h->dwSignature) != NCM_HDR16_SIG)
		goto bad;
	at = UGETW(h->wNdpIndex);
	for (tables = 0; at != 0 && tables < 8; tables++) {
		n = offsetof(struct ncm_pointer16, dgram);
		if (at < sizeof(*h) || at + n > len)
			goto bad;
		t = (const void *)(p + at);
		size = UGETW(t->wLength);
		if (UGETDW(t->dwSignature) != 0x304d434e /* NCM0 */ ||
		    size < n || at + size > len)
			goto bad;
		n = (size - n) / sizeof(*d);
		for (i = 0, d = t->dgram; i < n; i++, d++) {
			uint32_t where = UGETW(d->wDatagramIndex);
			uint32_t many = UGETW(d->wDatagramLen);

			if (where == 0 || many == 0)
				break;
			if (where + many > len)
				goto bad;
			ipheth_frame(sc, ml, p + where, many);
		}
		at = UGETW(t->wNextNdpIndex);
	}
	return;
bad:
	sc->sc_ac.ac_if.if_ierrors++;
}

void
ipheth_rxeof(struct usbd_xfer *xfer, void *priv, usbd_status status)
{
	struct ipheth_xfer *x = priv;
	struct ipheth_softc *sc = x->sc;
	struct ifnet *ifp = &sc->sc_ac.ac_if;
	struct mbuf_list ml = MBUF_LIST_INITIALIZER();
	uint32_t len;
	int s;

	if (usbd_is_dying(sc->sc_udev) || !(ifp->if_flags & IFF_RUNNING))
		return;
	if (status != USBD_NORMAL_COMPLETION) {
		if (status == USBD_NOT_STARTED || status == USBD_CANCELLED)
			return;
		if (usbd_ratecheck(&sc->sc_notice))
			printf("%s: receiving: %s\n", DEVNAME(sc), usbd_errstr(status));
		ifp->if_ierrors++;
		if (status == USBD_STALLED)
			usbd_clear_endpoint_stall_async(sc->sc_rx_pipe);
		else if (status == USBD_IOERROR)
			return;		/* it is gone, or will be */
	} else {
		usbd_get_xfer_status(xfer, NULL, NULL, &len, NULL);
		/* (one byte or none now and then: nothing) */
		if (sc->sc_ncm && len > 1)
			ipheth_ncm(sc, &ml, x->buf, len);
		else if (!sc->sc_ncm && len > IPHETH_PAD)
			ipheth_frame(sc, &ml, x->buf + IPHETH_PAD, len - IPHETH_PAD);
		if (!ml_empty(&ml)) {
			s = splnet();
			if_input(ifp, &ml);
			splx(s);
			if (!(ifp->if_flags & IFF_RUNNING) || x->xfer == NULL)
				return;
		}
	}
	ipheth_receive(x);
}
