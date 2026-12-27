/*
 * USB as Linux's wireless drivers see it, on OpenBSD's usbdi (core/usb.c).
 */
#ifndef _LINUX_USB_H
#define _LINUX_USB_H

#include <linux/types.h>
#include <linux/device.h>
#include <linux/list.h>
#include <linux/completion.h>
#include <linux/mod_devicetable.h>
#include <linux/errno.h>
#include <linux/gfp.h>
#include <linux/pm.h>
#include <linux/usb/ch9.h>

struct usbd_device;
struct usbd_interface;
struct usbd_pipe;
struct usbd_xfer;

struct usb_device_id {
	__u16		match_flags;
	__u16		idVendor, idProduct;
	__u16		bcdDevice_lo, bcdDevice_hi;
	__u8		bDeviceClass, bDeviceSubClass, bDeviceProtocol;
	__u8		bInterfaceClass, bInterfaceSubClass, bInterfaceProtocol;
	__u8		bInterfaceNumber;
	unsigned long	driver_info;
};
#define USB_DEVICE_ID_MATCH_VENDOR		0x0001
#define USB_DEVICE_ID_MATCH_PRODUCT		0x0002
#define USB_DEVICE_ID_MATCH_INT_CLASS		0x0080
#define USB_DEVICE_ID_MATCH_INT_SUBCLASS	0x0100
#define USB_DEVICE_ID_MATCH_INT_PROTOCOL	0x0200
#define USB_DEVICE_ID_MATCH_INT_NUMBER		0x0400
#define USB_DEVICE_ID_MATCH_DEVICE		0x0003
#define USB_DEVICE_ID_MATCH_INT_INFO		0x0380
#define USB_DEVICE(v, p)	.match_flags = USB_DEVICE_ID_MATCH_DEVICE, .idVendor = (v), .idProduct = (p)
#define USB_DEVICE_AND_INTERFACE_INFO(v, p, c, s, q)				\
	.match_flags = USB_DEVICE_ID_MATCH_INT_INFO | USB_DEVICE_ID_MATCH_DEVICE,	\
	.idVendor = (v), .idProduct = (p),					\
	.bInterfaceClass = (c), .bInterfaceSubClass = (s), .bInterfaceProtocol = (q)
#define USB_DEVICE_INTERFACE_NUMBER(v, p, n)					\
	.match_flags = USB_DEVICE_ID_MATCH_DEVICE | USB_DEVICE_ID_MATCH_INT_NUMBER,	\
	.idVendor = (v), .idProduct = (p), .bInterfaceNumber = (n)
#define USB_VENDOR_AND_INTERFACE_INFO(v, c, s, q)				\
	.match_flags = USB_DEVICE_ID_MATCH_INT_INFO | USB_DEVICE_ID_MATCH_VENDOR,	\
	.idVendor = (v), .bInterfaceClass = (c), .bInterfaceSubClass = (s), .bInterfaceProtocol = (q)

struct usb_host_endpoint { struct usb_endpoint_descriptor desc; };
struct usb_host_interface {
	struct usb_interface_descriptor desc;
	struct usb_host_endpoint *endpoint;
};
struct usb_bus { unsigned int sg_tablesize; bool no_sg_constraint; int busnum; };

struct usb_device {
	union { struct device dev; struct lx_device lx; };
	int			 devnum;
	int			 state;
	enum usb_device_speed	 speed;
	struct usb_bus		*bus, _bus;
	struct usb_device_descriptor descriptor;
	char			*product, *manufacturer, *serial;
	struct usbd_device	*udev;
	struct usbd_interface	*iface;
	struct usbd_pipe	*pipe[32];	/* by address, 16 more for in */
	struct rwlock		 lock;		/* of the pipes and control transfers */
};
#define USB_LX_ENDPOINTS	16
struct usb_interface {
	union { struct device dev; struct lx_device lx; };
	struct usb_host_interface *altsetting, *cur_altsetting;
	unsigned int		 num_altsetting;
	int			 needs_remote_wakeup;
	struct usb_device	 udev;
	struct usb_host_interface alt;
	struct usb_host_endpoint  ep[USB_LX_ENDPOINTS];
	struct usb_driver	*driver;
	int			 gone;
};
#define interface_to_usbdev(i)	(&(i)->udev)
#define to_usb_interface(d)	container_of(d, struct usb_interface, dev)
#define usb_get_intfdata(i)	dev_get_drvdata(&(i)->dev)
#define usb_set_intfdata(i, p)	dev_set_drvdata(&(i)->dev, p)
#define usb_get_dev(d)		(d)
#define usb_put_dev(d)		do { } while (0)
#define usb_get_intf(i)		(i)
#define usb_put_intf(i)		do { } while (0)

struct urb;
typedef void (*usb_complete_t)(struct urb *);
struct usb_anchor { struct list_head list; spinlock_t lock; int poisoned; };
struct urb {
	struct list_head	 anchor_list;
	struct usb_anchor	*anchor;
	struct usb_device	*dev;
	unsigned int		 pipe, transfer_flags;
	void			*transfer_buffer;
	dma_addr_t		 transfer_dma;
	unsigned int		 transfer_buffer_length, actual_length;
	int			 status, num_sgs, interval;
	struct scatterlist	*sg;
	void			*context;
	usb_complete_t		 complete;
	refcount_t		 refs;
	struct usbd_xfer	*xfer;
	u32			 xfer_size;
	volatile int		 busy;		/* on its way */
	int			 poisoned;
};
#define URB_ZERO_PACKET		0x0040
#define URB_NO_TRANSFER_DMA_MAP	0x0004
#define URB_SHORT_NOT_OK	0x0001

/* a pipe: where to, which way, what kind */
#define PIPE_INTERRUPT		1
#define PIPE_CONTROL		2
#define PIPE_BULK		3
#define lx_pipe(e, in, t)	((unsigned int)(t) << 30 | ((e) & 0xf) << 15 | ((in) ? 0x80 : 0))
#define usb_sndctrlpipe(d, e)	lx_pipe(e, 0, PIPE_CONTROL)
#define usb_rcvctrlpipe(d, e)	lx_pipe(e, 1, PIPE_CONTROL)
#define usb_sndbulkpipe(d, e)	lx_pipe(e, 0, PIPE_BULK)
#define usb_rcvbulkpipe(d, e)	lx_pipe(e, 1, PIPE_BULK)
#define usb_sndintpipe(d, e)	lx_pipe(e, 0, PIPE_INTERRUPT)
#define usb_rcvintpipe(d, e)	lx_pipe(e, 1, PIPE_INTERRUPT)
#define usb_pipein(p)		(((p) & 0x80) != 0)
#define usb_pipeendpoint(p)	(((p) >> 15) & 0xf)
#define usb_pipetype(p)		((p) >> 30)

struct urb *usb_alloc_urb(int, gfp_t);
void	usb_init_urb(struct urb *);
void	usb_free_urb(struct urb *);
int	usb_submit_urb(struct urb *, gfp_t);
void	usb_kill_urb(struct urb *);
int	usb_unlink_urb(struct urb *);
void	usb_poison_urb(struct urb *);
void	usb_unpoison_urb(struct urb *);
void	init_usb_anchor(struct usb_anchor *);
void	usb_anchor_urb(struct urb *, struct usb_anchor *);
void	usb_unanchor_urb(struct urb *);
void	usb_kill_anchored_urbs(struct usb_anchor *);
int	usb_wait_anchor_empty_timeout(struct usb_anchor *, unsigned int);
int	usb_control_msg(struct usb_device *, unsigned int, __u8, __u8, __u16, __u16, void *, __u16, int);
int	usb_bulk_msg(struct usb_device *, unsigned int, void *, int, int *, int);
int	usb_set_interface(struct usb_device *, int, int);
int	usb_reset_device(struct usb_device *);
int	usb_clear_halt(struct usb_device *, unsigned int);
u16	usb_maxpacket(struct usb_device *, unsigned int);
#define usb_interrupt_msg	usb_bulk_msg
#define usb_get_urb(u)		({ refcount_inc(&(u)->refs); (u); })
#define usb_free_coherent(d, n, p, a) do { } while (0)
#define usb_queue_reset_device(i) do { } while (0)
#define usb_enable_lpm(d)	do { } while (0)
#define usb_disable_lpm(d)	0

static inline void
usb_fill_bulk_urb(struct urb *u, struct usb_device *d, unsigned int p, void *b, int n, usb_complete_t f, void *c)
{
	u->dev = d;
	u->pipe = p;
	u->transfer_buffer = b;
	u->transfer_buffer_length = n;
	u->complete = f;
	u->context = c;
}
#define usb_fill_int_urb(u, d, p, b, n, f, c, i) (usb_fill_bulk_urb(u, d, p, b, n, f, c), (u)->interval = (i))

struct usb_driver {
	const char		 *name;
	int			(*probe)(struct usb_interface *, const struct usb_device_id *);
	void			(*disconnect)(struct usb_interface *);
	int			(*suspend)(struct usb_interface *, pm_message_t);
	int			(*resume)(struct usb_interface *);
	int			(*reset_resume)(struct usb_interface *);
	const struct usb_device_id *id_table;
	struct device_driver	  driver;
	unsigned int		  no_dynamic_id:1, supports_autosuspend:1, disable_hub_initiated_lpm:1, soft_unbind:1;
};
/* The build makes the list of a module's drivers from these (tools/mkwlan.py). */
#define module_usb_driver(d)	extern struct usb_driver lx_usb_##d __attribute__((alias(#d)))
int	lx_usb_register(struct usb_driver *);
#define usb_register(d)		lx_usb_register(d)
#define usb_deregister(d)	do { } while (0)

#endif
