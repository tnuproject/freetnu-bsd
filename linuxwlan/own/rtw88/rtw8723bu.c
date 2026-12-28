/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Realtek RTL8723BU: Wi-Fi 4 and Bluetooth behind USB. The chip is the one of
 * rtw8723b.c, which rtw88 has only behind SDIO; the two of its interfaces that
 * are Bluetooth belong to the driver for that.
 */
#include <linux/module.h>
#include <linux/usb.h>
#include "../../rtw88/main.h"
#include "../../rtw88/rtw8723b.h"
#include "../../rtw88/usb.h"

#define CARD(v, p) { USB_DEVICE_AND_INTERFACE_INFO(v, p, 0xff, 0xff, 0xff), \
	.driver_info = (kernel_ulong_t)&rtw8723b_hw_spec }

static const struct usb_device_id rtw8723bu_ids[] = {
	CARD(0x0bda, 0xb720),
	CARD(0x7392, 0xa611),	/* Edimax EW-7611ULB */
	{ },
};
MODULE_DEVICE_TABLE(usb, rtw8723bu_ids);

static struct usb_driver rtw8723bu_driver = {
	.name = "rtw8723bu",
	.id_table = rtw8723bu_ids,
	.probe = rtw_usb_probe,
	.disconnect = rtw_usb_disconnect,
};
module_usb_driver(rtw8723bu_driver);

MODULE_DESCRIPTION("Realtek RTL8723BU");
MODULE_LICENSE("Dual BSD/GPL");
