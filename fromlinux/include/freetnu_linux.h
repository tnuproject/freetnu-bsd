/*
 * FreeTNU: what the drivers in fromlinux/ use of Linux's kernel and OpenBSD's
 * DRM code does not have in its own headers. Read before every file of
 * theirs. BSD 2-Clause license, see LICENSE.
 */
#ifndef _FREETNU_LINUX_H
#define _FREETNU_LINUX_H

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/ioccom.h>
#include <sys/proc.h>
#include <sys/rwlock.h>
#include <sys/mutex.h>

#include <linux/kernel.h>
#include <linux/bitmap.h>
#include <linux/mutex.h>
#include <linux/spinlock.h>
#include <linux/rwsem.h>
#include <linux/cleanup.h>
#include <linux/slab.h>
#include <linux/mm.h>
#include <linux/pci.h>
#include <linux/dma-mapping.h>
#include <linux/sysfs.h>
#include <linux/kobject.h>
#include <linux/device.h>
#include <linux/bitfield.h>
#include <linux/ascii85.h>
#include <linux/pid.h>
#include <linux/interrupt.h>

#include <linux/dma-fence-array.h>
#include <linux/firmware.h>
#include <linux/dmi.h>
#include <freetnu.h>
#include <gfx.h>

/* OpenBSD's words for setting a bit; Xe has a use of its own for the names */
#undef SET
#undef CLR

/* Linux's PAGE_MASK keeps the page, the BSDs' the offset in it: tools/
 * linux_sync.py gives Linux's its own name */
#define LINUX_PAGE_MASK		(~(unsigned long)PAGE_MASK)

/* ---- locks ---- */

#define mutex_init(l)		rw_init(l, #l)
#define init_rwsem(l)		rw_init(l, #l)
#ifndef spin_lock_init
#define spin_lock_init(l)	mtx_init(l, IPL_TTY)
#endif
#ifndef might_lock
#define might_lock(l)		do { } while (0)
#endif

#define DEFINE_GUARD(name, type, lock, unlock)				\
	DEFINE_CLASS(name, type, if (_T) { unlock; }, ({ lock; _T; }), type _T)

/* a guard that may fail: the class name##ext holds NULL then */
#define DEFINE_GUARD_COND(name, ext, trylock, cond...)			\
	DEFINE_CLASS(name##ext, class_##name##_t,			\
	    if (_T) { class_##name##_destructor(&_T); },		\
	    ({ int _RET = (trylock); (void)_RET; (cond) ? _T : NULL; }), class_##name##_t _T)

DEFINE_GUARD(rwsem_write, struct rwlock *, down_write(_T), up_write(_T))
DEFINE_GUARD(spinlock, struct mutex *, spin_lock(_T), spin_unlock(_T))
DEFINE_GUARD(spinlock_irq, struct mutex *, spin_lock_irq(_T), spin_unlock_irq(_T))

#ifndef raw_spin_lock_init
#define raw_spin_lock_init(l)	mtx_init(l, IPL_TTY)
#endif

/* interrupts do not run beside a driver here */
#define synchronize_irq(n)	do { } while (0)

/* ---- numbers and strings ---- */

static inline void
bitmap_shift_left(unsigned long *to, const unsigned long *from, unsigned int by, unsigned int n)
{
	unsigned int bit;

	for (bit = n; bit-- > 0; )
		if (bit >= by && (from[(bit - by) / BITS_PER_LONG] >> ((bit - by) % BITS_PER_LONG) & 1))
			to[bit / BITS_PER_LONG] |= 1UL << (bit % BITS_PER_LONG);
		else
			to[bit / BITS_PER_LONG] &= ~(1UL << (bit % BITS_PER_LONG));
}

#ifndef sprintf
#define sprintf(to, fmt...)	snprintf(to, INT_MAX, fmt)
#endif

static inline const char *
str_up_down(bool up)
{
	return up ? "up" : "down";
}

static inline char *
strstr(const char *s, const char *what)
{
	size_t n = strlen(what);

	for (; *s; s++)
		if (strncmp(s, what, n) == 0)
			return (char *)s;
	return n ? NULL : (char *)s;
}

#define const_ilog2(n)		(63 - __builtin_clzll(n))
#define PHYS_PFN(x)		((unsigned long)((x) >> PAGE_SHIFT))

static inline unsigned long
find_last_bit(const unsigned long *p, unsigned long n)
{
	unsigned long bit;

	for (bit = n; bit-- > 0; )
		if (p[bit / BITS_PER_LONG] >> (bit % BITS_PER_LONG) & 1)
			return bit;
	return n;
}

static inline unsigned long
freetnu_next_bit(const unsigned long *p, unsigned long n, unsigned long bit, bool set)
{
	for (; bit < n; bit++)
		if ((p[bit / BITS_PER_LONG] >> (bit % BITS_PER_LONG) & 1) == set)
			break;
	return bit;
}

/* b..e: every run of bits that are (not) set */
#define for_each_set_bitrange(b, e, p, n)				\
	for ((b) = 0; (b) = freetnu_next_bit(p, n, b, true),		\
	    (e) = freetnu_next_bit(p, n, b, false), (b) < (n); (b) = (e) + 1)
#define for_each_clear_bitrange(b, e, p, n)				\
	for ((b) = 0; (b) = freetnu_next_bit(p, n, b, false),		\
	    (e) = freetnu_next_bit(p, n, b, true), (b) < (n); (b) = (e) + 1)
#define for_each_clear_bitrange_from(b, e, p, n)			\
	for (; (b) = freetnu_next_bit(p, n, b, false),			\
	    (e) = freetnu_next_bit(p, n, b, true), (b) < (n); (b) = (e) + 1)

#ifndef FIELD_FIT
#define FIELD_FIT(mask, v)	((((u64)(v) << __builtin_ctzll(mask)) & ~(u64)(mask)) == 0)
#endif

/* ---- memory ---- */

struct sysinfo {
	unsigned long totalram;
	unsigned int mem_unit;
};

static inline void
si_meminfo(struct sysinfo *si)
{
	si->totalram = totalram_pages();
	si->mem_unit = PAGE_SIZE;
}

/* what a pointer points at grows: the old size is not known, so the caller
 * must not have more than doubled it (as Xe does) */
static inline void *
freetnu_krealloc_double(void *old, size_t size, gfp_t gfp)
{
	void *p = kmalloc(size, gfp);

	if (p) {
		memcpy(p, old, size / 2);
		kfree(old);
	}
	return p;
}

void __iomem *freetnu_ioremap_wc(phys_addr_t, size_t);
#define devm_ioremap_wc(dev, pa, len)	freetnu_ioremap_wc(pa, len)

/* objects of one size: the allocator does as well */
struct kmem_cache {
	size_t size;
};

#define SLAB_HWCACHE_ALIGN	0
#define KMEM_CACHE(s, flags)	kmem_cache_create(#s, sizeof(struct s), 0, flags, NULL)

static inline struct kmem_cache *
kmem_cache_create(const char *name, size_t size, size_t align, int flags, void (*ctor)(void *))
{
	struct kmem_cache *c = kzalloc(sizeof(*c), GFP_KERNEL);

	c->size = size;
	return c;
}

static inline void
kmem_cache_destroy(struct kmem_cache *c)
{
	kfree(c);
}

static inline void *
kmem_cache_alloc(struct kmem_cache *c, gfp_t gfp)
{
	return kmalloc(c->size, gfp);
}

static inline void *
kmem_cache_zalloc(struct kmem_cache *c, gfp_t gfp)
{
	return kzalloc(c->size, gfp);
}

static inline void
kmem_cache_free(struct kmem_cache *c, void *p)
{
	kfree(p);
}

/* ---- processes ---- */

#define current			curproc

/* ---- fences ---- */

struct dma_fence_array *dma_fence_array_alloc(int);
void dma_fence_array_init(struct dma_fence_array *, int, struct dma_fence **, u64, unsigned, bool);

/* a buffer of another card: OpenBSD's DRM has no such thing yet */
#define dma_buf_map_attachment(a, dir)		((struct sg_table *)ERR_PTR(-EOPNOTSUPP))
#define dma_buf_unmap_attachment(a, sg, dir)	do { (void)(a); (void)(sg); } while (0)
#define dma_buf_move_notify(b)			do { (void)(b); } while (0)

/* ---- work ---- */

struct wait_queue_entry;
long wait_woken(struct wait_queue_entry *, unsigned int, long);

#define disable_work_sync(w)	cancel_work_sync(w)

/* ---- devices ---- */

/* the driver's softc begins with these: see freetnu/drm/linux_glue.h */
struct pci_dev *freetnu_to_pci_dev(struct device *);
#define to_pci_dev(d)		freetnu_to_pci_dev(d)

/* nothing is undone when a device goes (see linux/device.h): but now it is */
#define devm_release_action(dev, f, arg)	(f)(arg)
#define device_iommu_mapped(d)	false
#define xen_pv_domain()		0
#define dma_max_mapping_size(d)	((size_t)SIZE_MAX)

/* ---- tests of the driver, which are not here ---- */

#define XE_TEST_DECLARE(x)
#define XE_TEST_ONLY(x)		0

#endif
