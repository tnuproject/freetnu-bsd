/*
 * The tables of a USB device, by the names Linux uses (USB 2.0, chapter 9).
 */
#ifndef _LINUX_USB_CH9_H
#define _LINUX_USB_CH9_H

#include <linux/types.h>

struct usb_device_descriptor {
	__u8	bLength, bDescriptorType;
	__le16	bcdUSB;
	__u8	bDeviceClass, bDeviceSubClass, bDeviceProtocol, bMaxPacketSize0;
	__le16	idVendor, idProduct, bcdDevice;
	__u8	iManufacturer, iProduct, iSerialNumber, bNumConfigurations;
} __packed;
struct usb_interface_descriptor {
	__u8	bLength, bDescriptorType, bInterfaceNumber, bAlternateSetting, bNumEndpoints;
	__u8	bInterfaceClass, bInterfaceSubClass, bInterfaceProtocol, iInterface;
} __packed;
struct usb_endpoint_descriptor {
	__u8	bLength, bDescriptorType, bEndpointAddress, bmAttributes;
	__le16	wMaxPacketSize;
	__u8	bInterval;
} __packed;

/* (core/usb.c sees OpenBSD's numbers for these too, which are others) */
enum usb_device_speed { LX_USB_SPEED_UNKNOWN, LX_USB_SPEED_LOW, LX_USB_SPEED_FULL, LX_USB_SPEED_HIGH, LX_USB_SPEED_WIRELESS, LX_USB_SPEED_SUPER, LX_USB_SPEED_SUPER_PLUS };
#ifndef LX_OWN
#define USB_SPEED_UNKNOWN	LX_USB_SPEED_UNKNOWN
#define USB_SPEED_LOW		LX_USB_SPEED_LOW
#define USB_SPEED_FULL		LX_USB_SPEED_FULL
#define USB_SPEED_HIGH		LX_USB_SPEED_HIGH
#define USB_SPEED_WIRELESS	LX_USB_SPEED_WIRELESS
#define USB_SPEED_SUPER		LX_USB_SPEED_SUPER
#define USB_SPEED_SUPER_PLUS	LX_USB_SPEED_SUPER_PLUS
#endif
#define USB_STATE_NOTATTACHED	0
#define USB_STATE_CONFIGURED	7
#define USB_DIR_OUT		0
#define USB_DIR_IN		0x80
#define USB_TYPE_STANDARD	0x00
#define USB_TYPE_CLASS		0x20
#define USB_TYPE_VENDOR		0x40
#define USB_RECIP_DEVICE	0
#define USB_RECIP_INTERFACE	1
#define USB_RECIP_ENDPOINT	2
#define USB_ENDPOINT_NUMBER_MASK 0x0f
#define USB_ENDPOINT_XFERTYPE_MASK 3
#define USB_ENDPOINT_XFER_BULK	2
#define USB_ENDPOINT_XFER_INT	3
#define USB_CTRL_GET_TIMEOUT	5000
#define USB_CTRL_SET_TIMEOUT	5000
#define USB_CLASS_VENDOR_SPEC	0xff

#define usb_endpoint_num(e)		((e)->bEndpointAddress & USB_ENDPOINT_NUMBER_MASK)
#define usb_endpoint_type(e)		((e)->bmAttributes & USB_ENDPOINT_XFERTYPE_MASK)
#define usb_endpoint_dir_in(e)		(((e)->bEndpointAddress & USB_DIR_IN) != 0)
#define usb_endpoint_dir_out(e)		(!usb_endpoint_dir_in(e))
#define usb_endpoint_xfer_bulk(e)	(usb_endpoint_type(e) == USB_ENDPOINT_XFER_BULK)
#define usb_endpoint_xfer_int(e)	(usb_endpoint_type(e) == USB_ENDPOINT_XFER_INT)
#define usb_endpoint_is_bulk_in(e)	(usb_endpoint_xfer_bulk(e) && usb_endpoint_dir_in(e))
#define usb_endpoint_is_bulk_out(e)	(usb_endpoint_xfer_bulk(e) && usb_endpoint_dir_out(e))
#define usb_endpoint_is_int_in(e)	(usb_endpoint_xfer_int(e) && usb_endpoint_dir_in(e))
#define usb_endpoint_is_int_out(e)	(usb_endpoint_xfer_int(e) && usb_endpoint_dir_out(e))
#define usb_endpoint_maxp(e)		(le16_to_cpu((e)->wMaxPacketSize) & 0x7ff)

#endif
