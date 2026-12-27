/*
 * USB adapters: a driver of Linux on OpenBSD's usbdi.
 */
#define LX_OWN
#include "../include/lx.h"
#include <sys/device.h>
/* both sides have tables of these names; they are the same bytes */
#define usb_device_descriptor	lx_usb_device_descriptor
#define usb_interface_descriptor lx_usb_interface_descriptor
#define usb_endpoint_descriptor	lx_usb_endpoint_descriptor
#include <linux/usb.h>
#undef usb_device_descriptor
#undef usb_interface_descriptor
#undef usb_endpoint_descriptor
#include <linux/workqueue.h>
#include <dev/usb/usb.h>
#include <dev/usb/usbdi.h>
#include <dev/usb/usbdi_util.h>
#include <dev/usb/usbdivar.h>
#include <freetnu.h>
#include "core.h"

static const struct usb_device_id *
id_for(const struct usb_driver *d, const struct usb_attach_arg *u)
{
	usb_interface_descriptor_t *i = usbd_get_interface_descriptor(u->iface);
	const struct usb_device_id *t;

	if (i == NULL)
		return (NULL);
	for (t = d->id_table; t->match_flags != 0; t++)
		if ((!(t->match_flags & USB_DEVICE_ID_MATCH_VENDOR) || t->idVendor == u->vendor) &&
		    (!(t->match_flags & USB_DEVICE_ID_MATCH_PRODUCT) || t->idProduct == u->product) &&
		    (!(t->match_flags & USB_DEVICE_ID_MATCH_INT_CLASS) || t->bInterfaceClass == i->bInterfaceClass) &&
		    (!(t->match_flags & USB_DEVICE_ID_MATCH_INT_SUBCLASS) || t->bInterfaceSubClass == i->bInterfaceSubClass) &&
		    (!(t->match_flags & USB_DEVICE_ID_MATCH_INT_PROTOCOL) || t->bInterfaceProtocol == i->bInterfaceProtocol) &&
		    (!(t->match_flags & USB_DEVICE_ID_MATCH_INT_NUMBER) || t->bInterfaceNumber == i->bInterfaceNumber))
			return (t);
	return (NULL);
}

static struct usb_driver *
driver_for(const struct usb_attach_arg *u, const struct usb_device_id **id)
{
	struct usb_driver **d;

	if (u->iface == NULL)
		return (NULL);
	for (d = lx_usb_drivers; *d != NULL; d++)
		if ((*id = id_for(*d, u)) != NULL)
			return (*d);
	return (NULL);
}

static int
lxu_match(struct device *parent, void *match, void *aux)
{
	const struct usb_device_id *id;

	return (driver_for(aux, &id) != NULL ? UMATCH_VENDOR_PRODUCT_CONF_IFACE : UMATCH_NONE);
}

#define EP_INDEX(a)	(((a) & 0xf) | ((a) & 0x80 ? 16 : 0))

static void
lxu_attach(struct device *parent, struct device *self, void *aux)
{
	struct usb_interface *f = (struct usb_interface *)self;
	struct usb_attach_arg *u = aux;
	struct usb_device *d = &f->udev;
	usb_interface_descriptor_t *id = usbd_get_interface_descriptor(u->iface);
	const struct usb_device_id *match;
	int i, error;

	f->driver = driver_for(u, &match);
	strlcpy(d->dev.dv_xname, self->dv_xname, sizeof(d->dev.dv_xname));
	d->udev = u->device;
	d->iface = u->iface;
	d->bus = &d->_bus;
	d->state = USB_STATE_CONFIGURED;
	d->devnum = u->device->address;
	rw_init(&d->lock, "lxusb");
	d->product = u->device->product;
	d->manufacturer = u->device->vendor;
	d->serial = u->device->serial;
	switch (u->device->speed) {
	case USB_SPEED_LOW: d->speed = LX_USB_SPEED_LOW; break;
	case USB_SPEED_FULL: d->speed = LX_USB_SPEED_FULL; break;
	case USB_SPEED_HIGH: d->speed = LX_USB_SPEED_HIGH; break;
	default: d->speed = LX_USB_SPEED_SUPER; break;
	}
	memcpy(&d->descriptor, usbd_get_device_descriptor(u->device), sizeof(d->descriptor));

	f->altsetting = f->cur_altsetting = &f->alt;
	f->num_altsetting = 1;
	memcpy(&f->alt.desc, id, sizeof(f->alt.desc));
	f->alt.endpoint = f->ep;
	f->alt.desc.bNumEndpoints = min(id->bNumEndpoints, USB_LX_ENDPOINTS);
	for (i = 0; i < f->alt.desc.bNumEndpoints; i++) {
		usb_endpoint_descriptor_t *e = usbd_interface2endpoint_descriptor(u->iface, i);
		int t;

		if (e == NULL) {
			f->alt.desc.bNumEndpoints = i;
			break;
		}
		memcpy(&f->ep[i].desc, e, sizeof(f->ep[i].desc));
		t = UE_GET_XFERTYPE(e->bmAttributes);
		if (t != UE_BULK && t != UE_INTERRUPT)
			continue;
		if (usbd_open_pipe(u->iface, e->bEndpointAddress, USBD_EXCLUSIVE_USE, &d->pipe[EP_INDEX(e->bEndpointAddress)]) != 0)
			printf("%s: endpoint 0x%02x cannot be used\n", self->dv_xname, e->bEndpointAddress);
	}
	error = f->driver->probe(f, match);
	if (error != 0) {
		printf("%s: the driver could not start it (error %d)\n", self->dv_xname, error);
		f->driver = NULL;
	}
}

static int
lxu_detach(struct device *self, int flags)
{
	struct usb_interface *f = (struct usb_interface *)self;
	struct usb_device *d = &f->udev;
	int i;

	f->gone = 1;
	d->state = USB_STATE_NOTATTACHED;
	for (i = 0; i < nitems(d->pipe); i++)
		if (d->pipe[i] != NULL)
			usbd_abort_pipe(d->pipe[i]);
	if (f->driver != NULL)
		f->driver->disconnect(f);
	lx_devm_release(self);
	lx_devm_release(&d->dev);
	for (i = 0; i < nitems(d->pipe); i++)
		if (d->pipe[i] != NULL) {
			usbd_close_pipe(d->pipe[i]);
			d->pipe[i] = NULL;
		}
	return (0);
}

static int
lxu_activate(struct device *self, int act)
{
	if (((struct usb_interface *)self)->driver == NULL)
		return (0);
	if (act == DVACT_QUIESCE || act == DVACT_WAKEUP)
		return (lx_net_power(self, NULL, act == DVACT_WAKEUP));
	return (0);
}

static const struct cfattach lxu_ca = { sizeof(struct usb_interface), lxu_match, lxu_attach, lxu_detach, lxu_activate };
static struct cfdriver lxu_cd = { NULL, NULL, DV_IFNET };
static char lxu_name[16];

int	freetnu_usb_offer(void);	/* freetnu/usb.c: devices without a driver, again */

int
lx_usb_register(struct usb_driver *d)
{
	int i;

	for (i = 0; lx_usb_drivers[i] != NULL; i++)
		if (lx_usb_drivers[i] == d)
			return (0);
	if (i + 1 >= lx_usb_room)
		return (-ENOSPC);
	lx_usb_drivers[i] = d;
	return (0);
}

int
lx_usb_start(void)
{
	static long loc[] = { -1, -1, -1, -1, -1, -1 };
	static short no_parents[] = { -1 };
	static struct freetnu_cfimage im;

	if (lx_usb_drivers[0] == NULL)
		return (0);
	snprintf(lxu_name, sizeof(lxu_name), "%s-usb", lx_family);
	lxu_cd.cd_name = lxu_name;
	im.cf.cf_attach = &lxu_ca;
	im.cf.cf_driver = &lxu_cd;
	im.cf.cf_fstate = FSTATE_STAR;
	im.cf.cf_loc = loc;
	im.cf.cf_parents = no_parents;
	im.parent = "uhub";
	freetnu_config_image(&im);
	return (freetnu_usb_offer());
}

/* ---- transfers ---- */

static int
error_of(usbd_status s)
{
	switch (s) {
	case USBD_NORMAL_COMPLETION: case USBD_SHORT_XFER: return (0);
	case USBD_CANCELLED: return (-ENOENT);
	case USBD_STALLED: return (-EPIPE);
	case USBD_TIMEOUT: return (-ETIMEDOUT);
	case USBD_NOMEM: return (-ENOMEM);
	default: return (-EPROTO);
	}
}

struct urb *
usb_alloc_urb(int iso, gfp_t f)
{
	struct urb *u = kzalloc(sizeof(*u), f);

	if (u != NULL)
		usb_init_urb(u);
	return (u);
}

void
usb_init_urb(struct urb *u)
{
	memset(u, 0, sizeof(*u));
	INIT_LIST_HEAD(&u->anchor_list);
	refcount_set(&u->refs, 1);
}

void
usb_free_urb(struct urb *u)
{
	if (u == NULL || !refcount_dec_and_test(&u->refs))
		return;
	if (u->xfer != NULL)
		usbd_free_xfer(u->xfer);
	kfree(u);
}

/*
 * A pipe stops at an error; what waits in it goes on (its owner takes care
 * of the one that failed only).
 */
static void
pipe_go_on(struct usbd_pipe *p)
{
	struct usbd_xfer *x = SIMPLEQ_FIRST(&p->queue);

	if (p->running || p->aborting || x == NULL || x->status != USBD_NOT_STARTED)
		return;
	p->running = 1;
	if (p->methods->start(x) != USBD_IN_PROGRESS)
		p->running = 0;
}

struct go_on { struct work_struct work; struct usb_device *d; int pipe; struct usbd_device *u; };
static void
go_on_run(struct work_struct *w)
{
	struct go_on *g = container_of(w, struct go_on, work);
	int s = splusb();

	if (!usbd_is_dying(g->u) && g->d->state != USB_STATE_NOTATTACHED && g->d->pipe[g->pipe] != NULL)
		pipe_go_on(g->d->pipe[g->pipe]);
	splx(s);
	usbd_ref_decr(g->u);
	kfree(g);
}

static void
go_on_later(struct usb_device *d, int pipe)
{
	struct go_on *g = kzalloc(sizeof(*g), GFP_ATOMIC);

	if (g == NULL)
		return;
	g->d = d;
	g->u = d->udev;
	g->pipe = pipe;
	usbd_ref_incr(g->u);	/* (the device waits for this when it goes) */
	INIT_WORK(&g->work, go_on_run);
	schedule_work(&g->work);
}

static void
urb_ended(struct urb *u, usbd_status status)
{
	struct usb_device *d = u->dev;
	int pipe = EP_INDEX((u->pipe & 0x80) | usb_pipeendpoint(u->pipe));

	u->busy = 0;
	u->status = d->state == USB_STATE_NOTATTACHED ? -ESHUTDOWN : error_of(status);
	usb_unanchor_urb(u);
	if (status == USBD_STALLED)
		usbd_clear_endpoint_stall_async(d->pipe[pipe]);
	if (status == USBD_IOERROR || status == USBD_TIMEOUT)
		go_on_later(d, pipe);
	if (u->complete != NULL)
		u->complete(u);
	wakeup(u);
	usb_free_urb(u);
}

static void
xfer_done(struct usbd_xfer *x, void *arg, usbd_status status)
{
	struct urb *u = arg;
	u_int32_t n;

	usbd_get_xfer_status(x, NULL, NULL, &n, NULL);
	u->actual_length = n;
	urb_ended(u, status);
}

int
usb_submit_urb(struct urb *u, gfp_t f)
{
	struct usb_device *d = u->dev;
	int in = usb_pipein(u->pipe), flags = USBD_SHORT_XFER_OK, s;
	struct usbd_pipe *p;
	usbd_status e;

	if (d == NULL || d->state == USB_STATE_NOTATTACHED || usbd_is_dying(d->udev))
		return (-ENODEV);
	if (u->poisoned || (u->anchor != NULL && u->anchor->poisoned))
		return (-EPERM);
	if (u->busy)
		return (-EBUSY);
	if (usb_pipetype(u->pipe) == PIPE_CONTROL)
		return (-EINVAL);
	if ((p = d->pipe[EP_INDEX((in ? 0x80 : 0) | usb_pipeendpoint(u->pipe))]) == NULL)
		return (-ENOENT);
	if (u->xfer == NULL && (u->xfer = usbd_alloc_xfer(d->udev)) == NULL)
		return (-ENOMEM);
	if (u->xfer_size < u->transfer_buffer_length) {
		if (u->xfer_size != 0)
			usbd_free_buffer(u->xfer);
		u->xfer_size = 0;
		if (usbd_alloc_buffer(u->xfer, u->transfer_buffer_length) == NULL)
			return (-ENOMEM);
		u->xfer_size = u->transfer_buffer_length;
	}
	if (u->transfer_flags & URB_ZERO_PACKET)
		flags |= USBD_FORCE_SHORT_XFER;
	usbd_setup_xfer(u->xfer, p, u, u->transfer_buffer, u->transfer_buffer_length, flags, USBD_NO_TIMEOUT, xfer_done);
	u->status = -EINPROGRESS;
	u->actual_length = 0;
	u->busy = 1;
	refcount_inc(&u->refs);
	s = splusb();
	e = usbd_transfer(u->xfer);
	splx(s);
	if (e != USBD_IN_PROGRESS && e != USBD_NORMAL_COMPLETION) {
		u->busy = 0;
		u->status = error_of(e);
		usb_free_urb(u);
		return (u->status != 0 ? u->status : -EIO);
	}
	return (0);
}

static void
urb_stop(struct urb *u)
{
	struct usbd_xfer *x = u->xfer, *b;
	struct usbd_pipe *p;
	int s;

	if (!u->busy || x == NULL)
		return;
	s = splusb();
	p = x->pipe;
	if (SIMPLEQ_FIRST(&p->queue) == x) {
		p->methods->abort(x);
		pipe_go_on(p);
	} else {
		/* it has not been given to the controller yet */
		SIMPLEQ_FOREACH(b, &p->queue, next)
			if (SIMPLEQ_NEXT(b, next) == x)
				break;
		if (b == NULL) {
			splx(s);
			return;
		}
		SIMPLEQ_REMOVE_AFTER(&p->queue, b, next);
#ifdef DIAGNOSTIC
		x->busy_free = XFER_FREE;
#endif
		x->status = USBD_CANCELLED;
		x->actlen = 0;
		xfer_done(x, u, USBD_CANCELLED);
	}
	splx(s);
}

void
usb_kill_urb(struct urb *u)
{
	int i;

	if (u == NULL)
		return;
	u->poisoned++;
	urb_stop(u);
	for (i = 0; u->busy && i < 100; i++) {
		tsleep_nsec(u, PWAIT, "lxurb", MSEC_TO_NSEC(10));
		urb_stop(u);
	}
	u->poisoned--;
}

int
usb_unlink_urb(struct urb *u)
{
	if (!u->busy)
		return (-EIDRM);
	urb_stop(u);
	return (-EINPROGRESS);
}

void usb_poison_urb(struct urb *u) { if (u != NULL) { u->poisoned++; usb_kill_urb(u); } }
void usb_unpoison_urb(struct urb *u) { if (u != NULL && u->poisoned > 0) u->poisoned--; }

void
init_usb_anchor(struct usb_anchor *a)
{
	memset(a, 0, sizeof(*a));
	INIT_LIST_HEAD(&a->list);
}

void
usb_anchor_urb(struct urb *u, struct usb_anchor *a)
{
	refcount_inc(&u->refs);
	list_add_tail(&u->anchor_list, &a->list);
	u->anchor = a;
}

void
usb_unanchor_urb(struct urb *u)
{
	struct usb_anchor *a = u->anchor;

	if (a == NULL)
		return;
	list_del_init(&u->anchor_list);
	u->anchor = NULL;
	if (list_empty(&a->list))
		wakeup(a);
	usb_free_urb(u);
}

void
usb_kill_anchored_urbs(struct usb_anchor *a)
{
	struct urb *u;

	/* the last one first, as Linux does */
	while (!list_empty(&a->list)) {
		u = list_last_entry(&a->list, struct urb, anchor_list);
		refcount_inc(&u->refs);
		usb_kill_urb(u);
		usb_unanchor_urb(u);
		usb_free_urb(u);
	}
}

int
usb_wait_anchor_empty_timeout(struct usb_anchor *a, unsigned int ms)
{
	unsigned int i;

	for (i = 0; i < ms && !list_empty(&a->list); i += 10)
		tsleep_nsec(a, PWAIT, "lxurbs", MSEC_TO_NSEC(10));
	return (list_empty(&a->list));
}

/* ---- and requests that are waited for ---- */

int
usb_control_msg(struct usb_device *d, unsigned int pipe, __u8 req, __u8 type, __u16 value, __u16 index, void *data, __u16 len, int ms)
{
	usb_device_request_t r;
	usbd_status e;
	int n = 0;

	if (d->state == USB_STATE_NOTATTACHED || usbd_is_dying(d->udev))
		return (-ENODEV);
	r.bmRequestType = type;
	r.bRequest = req;
	USETW(r.wValue, value);
	USETW(r.wIndex, index);
	USETW(r.wLength, len);
	e = usbd_do_request_flags(d->udev, &r, data, USBD_SHORT_XFER_OK, &n, ms > 0 ? ms : USBD_DEFAULT_TIMEOUT);
	return (error_of(e) != 0 ? error_of(e) : n);
}

struct bulk { volatile int done; };
static void
bulk_done(struct urb *u)
{
	struct bulk *b = u->context;

	b->done = 1;
	wakeup(b);
}

int
usb_bulk_msg(struct usb_device *d, unsigned int pipe, void *data, int len, int *got, int ms)
{
	struct bulk b = { 0 };
	struct urb *u = usb_alloc_urb(0, GFP_KERNEL);
	int error, i;

	if (u == NULL)
		return (-ENOMEM);
	usb_fill_bulk_urb(u, d, pipe, data, len, bulk_done, &b);
	error = usb_submit_urb(u, GFP_KERNEL);
	if (error == 0) {
		for (i = 0; !b.done && (ms <= 0 || i < ms); i += 10)
			tsleep_nsec(&b, PWAIT, "lxbulk", MSEC_TO_NSEC(10));
		if (!b.done) {
			usb_kill_urb(u);
			error = -ETIMEDOUT;
		} else
			error = u->status;
		if (got != NULL)
			*got = u->actual_length;
	}
	usb_free_urb(u);
	return (error);
}

int
usb_set_interface(struct usb_device *d, int iface, int alt)
{
	return (alt == 0 ? 0 : -EINVAL);	/* (none of these adapters has another) */
}

int
usb_clear_halt(struct usb_device *d, unsigned int pipe)
{
	struct usbd_pipe *p = d->pipe[EP_INDEX((usb_pipein(pipe) ? 0x80 : 0) | usb_pipeendpoint(pipe))];

	return (p == NULL ? -ENOENT : error_of(usbd_clear_endpoint_stall(p)));
}

/* Asked for after the driver has let go of the device. */
int
usb_reset_device(struct usb_device *d)
{
	return (0);
}

u16
usb_maxpacket(struct usb_device *d, unsigned int pipe)
{
	struct usbd_pipe *p = d->pipe[EP_INDEX((usb_pipein(pipe) ? 0x80 : 0) | usb_pipeendpoint(pipe))];

	if (usb_pipeendpoint(pipe) == 0)	/* (that one has no pipe here) */
		return (UGETW(d->udev->def_ep_desc.wMaxPacketSize));
	return (p == NULL ? 0 : UGETW(p->endpoint->edesc->wMaxPacketSize) & 0x7ff);
}
