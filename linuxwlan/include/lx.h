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
#ifndef __bitwise
#define __bitwise
#endif
#define struct_group(name, ...) union { struct { __VA_ARGS__ }; struct { __VA_ARGS__ } name; }
#define struct_group_attr(name, attrs, ...) union { struct { __VA_ARGS__ } attrs; struct { __VA_ARGS__ } attrs name; }
#define __must_hold(l)
#include <linux/list.h>
#include <linux/spinlock.h>
#define spin_lock_init(l)	mtx_init(l, IPL_TTY)
#define spin_lock_bh(l)		mtx_enter(l)
#define spin_unlock_bh(l)	mtx_leave(l)
#include <linux/mutex.h>
#include <linux/delay.h>
#include <linux/jiffies.h>

/* Linux rounds up: with 100 ticks a second a wait of 5 ms would be none (what is for graphics stays as it is). */
#undef msecs_to_jiffies
#undef usecs_to_jiffies
#define msecs_to_jiffies(x)	((unsigned long)(((uint64_t)(x) * hz + 999) / 1000))
#define usecs_to_jiffies(x)	((unsigned long)(((uint64_t)(x) * hz + 999999) / 1000000))
#include <linux/iopoll.h>
#include <linux/slab.h>
#include <linux/mm.h>
#define kvmemdup(p, n, g)	kmemdup(p, n, g)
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
/* the layer below has these as they were: each argument evaluated twice */
#undef min
#undef max
#undef min3
#undef max3
#undef min_not_zero
#undef clamp
#undef clamp_val
#undef roundup
#undef round_up
#undef DIV_ROUND_CLOSEST
#define min(a, b)		({ __auto_type a_ = (a); __auto_type b_ = (b); a_ < b_ ? a_ : b_; })
#define max(a, b)		({ __auto_type a_ = (a); __auto_type b_ = (b); a_ > b_ ? a_ : b_; })
#define min3(a, b, c)		min(min(a, b), c)
#define max3(a, b, c)		max(max(a, b), c)
#define min_not_zero(a, b)	({ __auto_type a_ = (a); __auto_type b_ = (b); a_ == 0 ? b_ : b_ == 0 ? a_ : a_ < b_ ? a_ : b_; })
#define clamp(x, lo, hi)	({ __auto_type x_ = (x); __auto_type l_ = (lo); __auto_type h_ = (hi); x_ < l_ ? l_ : x_ > h_ ? h_ : x_; })
#define clamp_val(x, lo, hi)	({ __auto_type x_ = (x); clamp_t(__typeof(x_), x_, lo, hi); })
#define roundup(x, y)		({ __auto_type y_ = (y); (((x) + (y_ - 1)) / y_) * y_; })
#define round_up(x, y)		roundup(x, y)
#define DIV_ROUND_CLOSEST(x, d)	({ __auto_type x_ = (x); __auto_type d_ = (d); \
	((__typeof(x_))-1) > 0 || ((__typeof(d_))-1) > 0 || ((x_ > 0) == (d_ > 0)) ? (x_ + d_ / 2) / d_ : (x_ - d_ / 2) / d_; })
#define umax(a, b)		max_t(u64, a, b)
#define IPPROTO_ICMP		1
#define IPPROTO_TCP		6
#define IPPROTO_UDP		17
#ifndef __UNCONST
#define __UNCONST(p)		((void *)(unsigned long)(const void *)(p))
#endif
#define ENOSR		63
#define ELNRNG		48
#define ERFKILL		132		/* (none of OpenBSD's) */
#ifndef ECOMM
#define ECOMM		70
#endif
#define assign_bit(b, p, on)	do { if (on) set_bit(b, p); else clear_bit(b, p); } while (0)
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
#define __cpu_to_le64(x) cpu_to_le64(x)
#define __cpu_to_be16(x) cpu_to_be16(x)
#define __be16_to_cpu(x) be16_to_cpu(x)
#define __le16_to_cpup(p) le16_to_cpup(p)
#define __le32_to_cpup(p) le32_to_cpup(p)
static inline s32 sign_extend32(u32 v, int b) { return ((s32)(v << (31 - b)) >> (31 - b)); }
/* kzalloc_obj(x [, gfp]) and its family: memory for an object by its type */
#define lx_gfp(a, g, ...) (g)
#define kzalloc_obj(o, ...)	((typeof(o) *)kzalloc(sizeof(o), lx_gfp(0, ##__VA_ARGS__, GFP_KERNEL)))
#define kmalloc_obj(o, ...)	((typeof(o) *)kmalloc(sizeof(o), lx_gfp(0, ##__VA_ARGS__, GFP_KERNEL)))
#define kzalloc_objs(o, n, ...)	((typeof(o) *)kcalloc(n, sizeof(o), lx_gfp(0, ##__VA_ARGS__, GFP_KERNEL)))
#define kmalloc_objs(o, n, ...)	((typeof(o) *)kmalloc_array(n, sizeof(o), lx_gfp(0, ##__VA_ARGS__, GFP_KERNEL)))
#define devm_kzalloc_obj(d, o, ...)	((typeof(o) *)devm_kzalloc(d, sizeof(o), GFP_KERNEL))
#define devm_kmalloc_obj(d, o, ...)	devm_kzalloc_obj(d, o)
#define devm_kzalloc_objs(d, o, n, ...)	((typeof(o) *)devm_kcalloc(d, n, sizeof(o), GFP_KERNEL))
#define kzalloc_flex(o, m, n, ...) ((typeof(o) *)kzalloc(sizeof(o) + (size_t)(n) * sizeof((o).m[0]), lx_gfp(0, ##__VA_ARGS__, GFP_KERNEL)))
#define kmalloc_flex(o, m, n, ...) ((typeof(o) *)kmalloc(sizeof(o) + (size_t)(n) * sizeof((o).m[0]), lx_gfp(0, ##__VA_ARGS__, GFP_KERNEL)))


#ifndef __initconst
#define __initconst
#endif
/* (all of a driver runs under one lock, on one processor at a time) */
#define NR_CPUS			1
#define num_possible_cpus()	1
#include <linux/percpu.h>
#include <linux/cpumask.h>
#include <linux/log2.h>
/* (also where a constant is wanted) */
#define roundup_pow_of_two(n)	((n) <= 1 ? 1UL : 1UL << (64 - __builtin_clzl((unsigned long)(n) - 1)))
#undef __acquire
#undef __release
#undef lock_map_acquire_read
#undef lock_map_release
#define __acquire(l)		do { } while (0)
#define __release(l)		do { } while (0)
#define lock_map_acquire_read(m) do { } while (0)
#define lock_map_release(m)	do { } while (0)
#define strcpy(d, s)		((char *)memcpy(d, s, strlen(s) + 1))
#define atomic_fetch_add_unless(v, n, u) ({ int o_ = atomic_read(v); if (o_ != (u)) atomic_add(n, v); o_; })
static inline u8 get_random_u8(void) { u8 v; get_random_bytes(&v, 1); return (v); }
#undef ____cacheline_aligned_in_smp
#undef ____cacheline_aligned
#define ____cacheline_aligned_in_smp __aligned(64)
#define ____cacheline_aligned	__aligned(64)
typedef int64_t time64_t;
#define ktime_get_boottime_seconds() ((time64_t)(ktime_get_boottime_ns() / 1000000000ULL))
int	lx_ratelimit(void);
#define net_ratelimit()		lx_ratelimit()
#ifndef time_before_eq
#define time_before_eq(a, b)	time_after_eq(b, a)
#endif
#define time_is_before_jiffies(a)	time_after(jiffies, a)
#define time_is_after_jiffies(a)	time_before(jiffies, a)
#define time_is_before_eq_jiffies(a)	time_after_eq(jiffies, a)

/* The entries up to e go from h to l. */
static inline void
list_cut_position(struct list_head *l, struct list_head *h, struct list_head *e)
{
	INIT_LIST_HEAD(l);
	if (list_empty(h) || e == h)
		return;
	l->next = h->next;
	l->next->prev = l;
	l->prev = e;
	h->next = e->next;
	h->next->prev = h;
	e->next = l;
}

#define L1_CACHE_ALIGN(n)	roundup2(n, 64)
struct debugfs_blob_wrapper { void *data; unsigned long size; };
int	lx_strcasecmp(const char *, const char *);
#define strcasecmp(a, b)	lx_strcasecmp(a, b)
#include <linux/scatterlist.h>
#include <linux/kthread.h>
#ifndef memzero_explicit
#define memzero_explicit(p, n)	explicit_bzero(p, n)
#endif
static inline int lx_isalpha(int c) { return ((c | 32) >= 'a' && (c | 32) <= 'z'); }
#undef isalpha
#define isalpha(c)		lx_isalpha(c)
#include <linux/mm.h>
static inline int lx_order(size_t n) { int o = 0; while (((size_t)PAGE_SIZE << o) < n) o++; return (o); }
#undef get_order
#define get_order(n)		lx_order(n)
#include <linux/platform_device.h>
#include <linux/of.h>
#define platform_driver_unregister(d)	do { } while (0)
/* (without the size where the target is an array) */
#undef strscpy
#define LX_STRSCPY2(d, s)	(strlcpy(d, s, sizeof(d)) >= sizeof(d) ? -E2BIG : (int)strlen(d))
#define LX_STRSCPY3(d, s, n)	((size_t)strlcpy(d, s, n) >= (size_t)(n) ? -E2BIG : (int)strlen(d))
#define LX_STRSCPY(a, b, c, f, ...) f
#define strscpy(...)		LX_STRSCPY(__VA_ARGS__, LX_STRSCPY3, LX_STRSCPY2)(__VA_ARGS__)
#ifndef sprintf
#define sprintf(b, ...)		lx_scnprintf(b, PAGE_SIZE, __VA_ARGS__)
#endif
#include <linux/interrupt.h>
#include <linux/etherdevice.h>
#endif
