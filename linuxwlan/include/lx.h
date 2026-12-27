/* Read before everything else by the drivers that come from Linux. */
#ifndef _LX_H
#define _LX_H
#include <sys/param.h>
#include <sys/systm.h>
#include <linux/types.h>
typedef uint32_t __wsum;
typedef uint16_t __sum16;
#include <linux/kernel.h>
#include <linux/err.h>
#include <linux/printk.h>
#define struct_group_tagged(tag, name, ...) union { struct { __VA_ARGS__ }; struct tag { __VA_ARGS__ } name; }
#include <linux/spinlock.h>
#define spin_lock_init(l)	mtx_init(l, IPL_TTY)
#define spin_lock_bh(l)		mtx_enter(l)
#define spin_unlock_bh(l)	mtx_leave(l)
#include <linux/mutex.h>
#include <linux/delay.h>
#include <linux/iopoll.h>
#include <linux/slab.h>
#include <linux/leds.h>
#include <linux/module.h>
#include <linux/bitops.h>
#include <linux/bitfield.h>
#include <linux/device.h>
#include <linux/minmax.h>
#include <linux/workqueue.h>
#include <linux/overflow.h>
#include <linux/string_choices.h>
#include <linux/cleanup.h>
#include <linux/unaligned.h>
#include <linux/rcupdate.h>
#ifndef KBUILD_MODNAME
#define KBUILD_MODNAME	"wlan"
#endif
#ifndef THIS_MODULE
#define THIS_MODULE	((struct module *)NULL)
#endif
#define IRQ_WAKE_THREAD	2
#undef mutex_init
#define mutex_init(m)	rw_init(m, "lxwlan")
struct pci_dev;
void *lx_memchr_inv(const void *, int, size_t);
#define memchr_inv(p, c, n)	lx_memchr_inv(p, c, n)
#undef BUILD_BUG_ON
#define BUILD_BUG_ON(c)		((void)sizeof(char[1 - 2 * !!(c)]))
#undef BUILD_BUG_ON_MSG
#define BUILD_BUG_ON_MSG(c, m)	BUILD_BUG_ON(c)
#undef DECLARE_BITMAP
#define DECLARE_BITMAP(x, n)	unsigned long x[BITS_TO_LONGS(n)]
#define BITS_TO_BYTES(n)	DIV_ROUND_UP(n, 8)
#define flex_array_size(p, m, n) ((size_t)(n) * sizeof((p)->m[0]))
#define struct_size_t(t, m, n)	(offsetof(t, m) + (size_t)(n) * sizeof(((t *)0)->m[0]))
#define roundup_u64(x, y)	((((x) + (y) - 1) / (y)) * (y))
#define umin(a, b)		min_t(u64, a, b)
#define umax(a, b)		max_t(u64, a, b)
#define IPPROTO_ICMP		1
#define IPPROTO_TCP		6
#define IPPROTO_UDP		17
#ifndef __UNCONST
#define __UNCONST(p)		((void *)(unsigned long)(const void *)(p))
#endif
#ifndef ECOMM
#define ECOMM		70
#endif
#define abs_diff(a, b)	({ typeof(a) a_ = (a); typeof(b) b_ = (b); a_ > b_ ? a_ - b_ : b_ - a_; })
#define WQ_BH		0
#define WQ_PERCPU	0
#define uint		unsigned int
#define S8_MIN		INT8_MIN
#define S8_MAX		INT8_MAX
#define S16_MIN		INT16_MIN
#define S16_MAX		INT16_MAX
#define __le16_to_cpu(x) le16_to_cpu(x)
#define __le32_to_cpu(x) le32_to_cpu(x)
#define __le64_to_cpu(x) le64_to_cpu(x)
#define __cpu_to_le16(x) cpu_to_le16(x)
#define __cpu_to_le32(x) cpu_to_le32(x)
#define __cpu_to_be16(x) cpu_to_be16(x)
#define __be16_to_cpu(x) be16_to_cpu(x)
static inline s32 sign_extend32(u32 v, int b) { return ((s32)(v << (31 - b)) >> (31 - b)); }
/* kzalloc_obj(x [, gfp]) and its family: memory for an object by its type */
#define lx_gfp(a, g, ...) (g)
#define kzalloc_obj(o, ...)	((typeof(o) *)kzalloc(sizeof(o), lx_gfp(0, ##__VA_ARGS__, GFP_KERNEL)))
#define kmalloc_obj(o, ...)	((typeof(o) *)kmalloc(sizeof(o), lx_gfp(0, ##__VA_ARGS__, GFP_KERNEL)))
#define kzalloc_objs(o, n, ...)	((typeof(o) *)kcalloc(n, sizeof(o), lx_gfp(0, ##__VA_ARGS__, GFP_KERNEL)))
#define kmalloc_objs(o, n, ...)	((typeof(o) *)kmalloc_array(n, sizeof(o), lx_gfp(0, ##__VA_ARGS__, GFP_KERNEL)))
#define kzalloc_flex(o, m, n, ...) ((typeof(o) *)kzalloc(sizeof(o) + (size_t)(n) * sizeof((o).m[0]), lx_gfp(0, ##__VA_ARGS__, GFP_KERNEL)))
#define kmalloc_flex(o, m, n, ...) ((typeof(o) *)kmalloc(sizeof(o) + (size_t)(n) * sizeof((o).m[0]), lx_gfp(0, ##__VA_ARGS__, GFP_KERNEL)))


#include <linux/etherdevice.h>
#endif
