/*
 * FreeTNU: what nouveau uses of Linux's kernel and freetnu_linux.h does not
 * have. Read before every file of the driver. BSD 2-Clause license, see
 * LICENSE.
 */
#ifndef _FREETNU_NOUVEAU_H
#define _FREETNU_NOUVEAU_H

#include <freetnu_linux.h>
#include <linux/i2c.h>
#include <linux/i2c-algo-bit.h>
#include <linux/io-mapping.h>
#include <linux/refcount.h>
#include <linux/uuid.h>
#include <linux/acpi.h>
#include <linux/elf.h>
#include <linux/scatterlist.h>
#include <linux/vmalloc.h>
#include <linux/pci.h>

/* ---- structures ---- */

/* members that also have a type of their own */
#define struct_group_tagged(tag, name, members...)			\
	union {								\
		struct { members };					\
		struct tag { members } name;				\
	}

/* a variable that ends in an array, with room for n of its elements */
#define DEFINE_RAW_FLEX(type, name, member, n)				\
	union {								\
		u8 bytes[struct_size_t(type, member, n)];		\
		type obj;						\
	} name##_u = {};						\
	type *name = (type *)&name##_u
#ifndef struct_size_t
#define struct_size_t(type, member, n)					\
	(sizeof(type) + sizeof(((type *)NULL)->member[0]) * (n))
#endif
#define __struct_size(p)	(sizeof(p##_u))
#define __member_size(p)	__builtin_object_size(p, 1)

/* ---- locks ---- */

#ifndef rwlock_init
#define rwlock_init(l)		mtx_init(l, IPL_TTY)
#endif
#define write_lock_irq(l)	mtx_enter(l)
#define write_unlock_irq(l)	mtx_leave(l)
#define read_lock_irqsave(l, f)	do { (void)(f); mtx_enter(l); } while (0)
#define read_unlock_irqrestore(l, f) do { (void)(f); mtx_leave(l); } while (0)

/* the last one gone: then with the lock held */
static inline bool
refcount_dec_and_mutex_lock(refcount_t *r, struct rwlock *l)
{
	int n = atomic_read(r);

	while (n > 1)
		if (atomic_try_cmpxchg(r, &n, n - 1))
			return false;
	mutex_lock(l);
	if (refcount_dec_and_test(r))
		return true;
	mutex_unlock(l);
	return false;
}

/* ---- numbers and strings ---- */

static inline char *
kstrndup(const char *s, size_t max, gfp_t gfp)
{
	size_t n = strnlen(s, max);
	char *p = kmalloc(n + 1, gfp);

	if (p) {
		memcpy(p, s, n);
		p[n] = 0;
	}
	return p;
}

static inline size_t
strcspn(const char *s, const char *stop)
{
	size_t n;
	const char *c;

	for (n = 0; s[n]; n++)
		for (c = stop; *c; c++)
			if (s[n] == *c)
				return n;
	return n;
}

static inline int
kstrtol(const char *s, unsigned int base, long *res)
{
	bool minus = *s == '-';
	unsigned long v = 0;
	int digits = 0;

	if (*s == '-' || *s == '+')
		s++;
	if (s[0] == '0' && (s[1] | 0x20) == 'x' && (base == 0 || base == 16)) {
		base = 16;
		s += 2;
	} else if (base == 0)
		base = s[0] == '0' ? 8 : 10;
	for (; *s && !(*s == '\n' && s[1] == 0); s++, digits++) {
		unsigned int d = *s >= '0' && *s <= '9' ? *s - '0' : (*s | 0x20) >= 'a' ? (*s | 0x20) - 'a' + 10 : 99;

		if (d >= base)
			return -EINVAL;
		if (v > (LONG_MAX - d) / base)
			return -ERANGE;
		v = v * base + d;
	}
	if (digits == 0)
		return -EINVAL;
	*res = minus ? -(long)v : (long)v;
	return 0;
}

#ifndef get_unaligned_le16
static inline u16 get_unaligned_le16(const void *p) { u16 v; memcpy(&v, p, sizeof(v)); return v; }
#endif

/* ---- registers and memory of the card ---- */

void __iomem *freetnu_ioremap(phys_addr_t, size_t);
void freetnu_iounmap(volatile void __iomem *);
#define ioremap(pa, len)	freetnu_ioremap(pa, len)
#define ioremap_wc(pa, len)	freetnu_ioremap_wc(pa, len)
#define iounmap(p)		freetnu_iounmap(p)

static inline struct io_mapping *
io_mapping_create_wc(resource_size_t base, unsigned long size)
{
	struct io_mapping *m = kzalloc(sizeof(*m), GFP_KERNEL);

	if (!m)
		return NULL;
	m->base = base;
	m->size = size;
	m->iomem = ioremap_wc(base, size);
	if (!m->iomem) {
		kfree(m);
		return NULL;
	}
	return m;
}

static inline void
io_mapping_free(struct io_mapping *m)
{
	iounmap(m->iomem);
	kfree(m);
}

#define IORESOURCE_MEM_64	0x00100000
unsigned long freetnu_resource_flags(struct pci_dev *, int bar);
#undef pci_resource_flags
#define pci_resource_flags(pdev, bar)	freetnu_resource_flags(pdev, bar)

/* the ROM with the card's BIOS */
int pci_enable_rom(struct pci_dev *);
void pci_disable_rom(struct pci_dev *);
void __iomem *pci_map_rom(struct pci_dev *, size_t *);
void pci_unmap_rom(struct pci_dev *, void __iomem *);

/* ---- buses to screens and sensors ---- */

struct i2c_board_info {
	char type[I2C_NAME_SIZE];
	unsigned short addr;
	void *platform_data;
};
#define I2C_BOARD_INFO(name, at)	.type = name, .addr = (at)

/* the driver moves the wires itself (CONFIG_NOUVEAU_I2C_INTERNAL_DEFAULT); this is for its other way */
struct nouveau_algo_bit_data {
	int udelay;
	int timeout;
	void *data;
	void (*setsda)(void *, int);
	void (*setscl)(void *, int);
	int (*getsda)(void *);
	int (*getscl)(void *);
	int (*pre_xfer)(struct i2c_adapter *);
	void (*post_xfer)(struct i2c_adapter *);
};
#define i2c_algo_bit_data nouveau_algo_bit_data

/* the converters for old TVs and digital screens on such a bus are not driven */
struct i2c_driver { struct { void *owner; } driver; };
struct i2c_client { struct { struct { void *owner; } *driver; } dev; };
#define i2c_unregister_device(c)	do { (void)(c); } while (0)

struct led_classdev { const char *name; };

/* ---- ACPI: freetnu.c of the driver asks the kernel ---- */

#undef CONFIG_ACPI
#undef CONFIG_AGP
/* `out` gets a buffer as it is, a number as 4 or 8 bytes, a package one
 * element after the other. The length of that, or less than 0 */
int nouveau_acpi_get(struct device *, const char *method, void *out, int room);
bool nouveau_acpi_has(struct device *, const char *method);	/* NULL: anything at all */
int nouveau_acpi_dsm(struct device *, const u8 guid[16], u32 rev, u32 f, const void *in, int len, void *out, int room);
bool nouveau_acpi_dsm_has(struct device *, const u8 guid[16], u32 rev, u32 f);
/* a method of the screen with this _ADR below the card */
int nouveau_acpi_screen(struct device *, u32 id, const char *method, u32 arg, u32 *out);
int nouveau_acpi_rom(struct device *, void *to, u32 offset, u32 length);

/* ---- the card and its drm device (freetnu/drm/linux_drm.c) ---- */

struct drm_device *freetnu_card_drm(struct device *);
int freetnu_card_irq(struct device *, irqreturn_t (*)(int, void *), void *, bool msi);
#undef pci_enable_msi
#define pci_enable_msi(pdev)	freetnu_has_msi(pdev)
int freetnu_has_msi(struct pci_dev *);		/* 0: yes */
struct drm_fb_helper;
struct drm_fb_helper_surface_size;
int nouveau_fbdev_probe(struct drm_fb_helper *, struct drm_fb_helper_surface_size *);
struct pci_dev *pci_get_domain_bus_and_slot(int, unsigned int, unsigned int);

/* ---- ranges of numbers, each with a pointer (a maple tree in Linux) ---- */

struct maple_tree { struct list_head all; };	/* struct maple_range, in order */
struct ma_state {
	struct maple_tree *tree;
	unsigned long index, last;
	bool found;		/* index..last is what was found last */
};
#define MT_FLAGS_LOCK_EXTERN	0
#define mt_init_flags(t, f)	INIT_LIST_HEAD(&(t)->all)
#define mt_set_external_lock(t, l) do { (void)(l); } while (0)
#define mtree_empty(t)		list_empty(&(t)->all)
void __mt_destroy(struct maple_tree *);
#define MA_STATE(name, t, first, end)					\
	struct ma_state name = { .tree = (t), .index = (first), .last = (end) }
void *mas_walk(struct ma_state *);
void *mas_find(struct ma_state *, unsigned long max);
void *mas_erase(struct ma_state *);
int mas_store_gfp(struct ma_state *, void *, gfp_t);
#define mas_for_each(mas, entry, max)					\
	while (((entry) = mas_find(mas, max)) != NULL)

/* ---- the rest ---- */

static inline void *
vmemdup_user(const void __user *from, size_t len)
{
	void *p = kvmalloc(len, GFP_KERNEL);

	if (!p)
		return ERR_PTR(-ENOMEM);
	if (copy_from_user(p, from, len)) {
		kvfree(p);
		return ERR_PTR(-EFAULT);
	}
	return p;
}

/* memory and devices see the same thing on a PC */
#define dma_sync_single_for_device(dev, at, len, dir)	do { } while (0)
#define dma_sync_single_for_cpu(dev, at, len, dir)	do { } while (0)

#define unrcu_pointer(p)	(p)
#define WQ_MAX_ACTIVE		512
#define VGA_RSRC_NORMAL_IO	0x04
#define VGA_RSRC_NORMAL_MEM	0x08
#define apple_gmux_present()	false
#define pci_ignore_hotplug(p)	do { } while (0)
#define pm_runtime_autosuspend(d) do { } while (0)

#define arch_io_reserve_memtype_wc(at, len)	do { } while (0)
#define arch_io_free_memtype_wc(at, len)	do { } while (0)
#define arch_phys_wc_add(at, len)		0
#define arch_phys_wc_del(n)			do { } while (0)
#define mmu_notifier_synchronize()		do { } while (0)
#define video_is_primary_device(dev)		freetnu_card_primary(dev)
bool freetnu_card_primary(struct device *);
struct pci_attach_args *freetnu_card_pa(struct device *);
#define get_device(d)		(d)
#define put_device(d)		do { (void)(d); } while (0)
#define PCI_CAP_ID_AGP		0x02
int pci_find_capability(struct pci_dev *, int);

struct ttm_buffer_object;
void freetnu_ttm_bo_unmap_pages(struct ttm_buffer_object *);
#define TASK_SIZE		VM_MAXUSER_ADDRESS
#define VM_MAP			0
#define __mutex_init(l, name, key) do { (void)(key); rw_init(l, name); } while (0)
#define page_address(p)		((void *)PMAP_DIRECT_MAP(VM_PAGE_TO_PHYS(p)))

#define array3_size(a, b, c)	array_size(array_size(a, b), c)
#define kzalloc_obj(x)		kzalloc(sizeof(x), GFP_KERNEL)
#define list_rotate_left(l)	do { if (!list_empty(l)) list_move_tail((l)->next, l); } while (0)
#define tolower(c)		((c) >= 'A' && (c) <= 'Z' ? (c) + 32 : (c))
#define strcasecmp(a, b)	strncasecmp(a, b, SIZE_MAX)
/* without the size: that of the array */
#define FREETNU_STRSCPY(d, s, n, ...)	(strscpy)(d, s, n)
#define strscpy(d, s, n...)	FREETNU_STRSCPY(d, s, ##n, sizeof(d))

static inline char *
strsep(char **at, const char *stop)
{
	char *s = *at, *end;

	if (!s)
		return NULL;
	end = s + strcspn(s, stop);
	*at = *end ? end + 1 : NULL;
	*end = 0;
	return s;
}

#define dma_alloc_noncoherent(dev, len, at, dir, gfp)	dma_alloc_coherent(dev, len, at, gfp)
#define dma_free_noncoherent(dev, len, p, at, dir)	dma_free_coherent(dev, len, p, at)

/* pages of a list, by their address for the card */
#define sg_dma_page_iter	sg_page_iter
#define for_each_sgtable_dma_page(st, iter, from)			\
	for (__sg_page_iter_start(iter, (st)->sgl, (st)->nents, from);	\
	    __sg_page_iter_next(iter); )
#define sg_virt(sg)		((void *)((char *)page_address(sg_page(sg)) + (sg)->offset))
static inline void
sg_init_one(struct scatterlist *sg, const void *p, unsigned int len)
{
	memset(sg, 0, sizeof(*sg));	/* its page is not asked for */
	sg->length = len;
	sg->end = 1;
}

/* the sleep of a loop that looks again */
#define HRTIMER_MODE_REL	0
#define schedule_hrtimeout(t, mode)	schedule_timeout(1)
#endif
