#ifndef _LINUX_MODULE_H
#define _LINUX_MODULE_H

#include <linux/export.h>
#include <linux/moduleparam.h>
#include <linux/kobject.h>
#include <linux/slab.h>
#include <linux/err.h>
#include <linux/printk.h>
#include <linux/string.h>

struct module;
#define MODULE_AUTHOR(x)		struct lx_nothing
#define MODULE_DESCRIPTION(x)		struct lx_nothing
#define MODULE_LICENSE(x)		struct lx_nothing
#define MODULE_FIRMWARE(x)		struct lx_nothing
#define MODULE_ALIAS(x)			struct lx_nothing
#define MODULE_VERSION(x)		struct lx_nothing
#define MODULE_IMPORT_NS(x)		struct lx_nothing
/* The build makes modules.pci and modules.usb from these (tools/mkwlan.py). */
#define MODULE_DEVICE_TABLE(bus, t)	const void *const lx_ids_##bus##_##t = t
/* What a module does when it is loaded: called by its entry (tools/mkwlan.py). */
#define module_init(f)			int lx_init_##f(void) { return (f()); }
#define module_exit(f)			void lx_exit_##f(void) { f(); }
#define __init
#define __exit
#define symbol_put(x)			do { } while (0)
#define request_module_nowait(f, n)	(printf("wlan: a card that needs the driver \"%s\", which is not here\n", n), 0)
static inline bool try_module_get(struct module *m) { return (true); }
static inline void module_put(struct module *m) { }

#endif
