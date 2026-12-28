/*
 * A device as Linux's wireless drivers see it. The first member is the
 * device of OpenBSD, so `struct device *' is the same thing for both.
 */
#ifndef _LINUX_DEVICE_H
#define _LINUX_DEVICE_H

#include <sys/types.h>
#include <sys/systm.h>
#include <sys/device.h>
#include <linux/slab.h>
#include <linux/types.h>
#include <linux/pm.h>
#include <linux/kobject.h>
#include <linux/printk.h>
#include <linux/mod_devicetable.h>

struct device_node;
struct device_driver {
	const char		*name;
	const void		*of_match_table;
	const struct dev_pm_ops	*pm;
	void			(*coredump)(struct device *);
};

/* Memory that goes away with the device (devm_). */
struct lx_res {
	struct lx_res	*next;
	void		*p;
	void		(*undo)(void *);
};

struct lx_device {
	struct device	 dev;
	void		*drvdata;
	uint64_t	 dma_mask;
	struct lx_res	*res;
};
#define lx_device(d)		((struct lx_device *)(d))
#define dev_get_drvdata(d)	(lx_device(d)->drvdata)
#define dev_set_drvdata(d, p)	(lx_device(d)->drvdata = (p))
#define dev_name(d)		((d)->dv_xname)
#define dev_driver_string(d)	((d)->dv_xname)

void	*lx_devm_alloc(struct device *, size_t);
int	 lx_devm_add(struct device *, void *, void (*)(void *));
void	 lx_devm_free(struct device *, void *);
void	 lx_devm_forget(struct device *, void *);
void	 lx_devm_release(struct device *);

#define devm_kzalloc(d, n, g)		lx_devm_alloc(d, n)
#define devm_kmalloc(d, n, g)		lx_devm_alloc(d, n)
#define devm_kcalloc(d, n, s, g)	lx_devm_alloc(d, (size_t)(n) * (s))
#define devm_kfree(d, p)		lx_devm_free(d, __UNCONST(p))
#define devm_add_action_or_reset(d, f, p) lx_devm_add(d, p, f)

static inline void *
devm_kmemdup(struct device *d, const void *p, size_t n, gfp_t g)
{
	void *q = lx_devm_alloc(d, n);

	if (q != NULL)
		memcpy(q, p, n);
	return (q);
}
#define devm_kmemdup_array(d, p, n, s, g) devm_kmemdup(d, p, (size_t)(n) * (s), g)
char	*lx_devm_kasprintf(struct device *, const char *, ...);
#define devm_kasprintf(d, g, ...)	lx_devm_kasprintf(d, __VA_ARGS__)
#define devm_kstrdup(d, s, g)		lx_devm_kasprintf(d, "%s", s)

void	lx_dev_printk(int, const struct device *, const char *, ...);
#define dev_printk(l, d, ...)	lx_dev_printk((l)[1] - '0', d, __VA_ARGS__)
#define dev_err(d, ...)		lx_dev_printk(3, d, __VA_ARGS__)
#define dev_crit(d, ...)	lx_dev_printk(2, d, __VA_ARGS__)
#define dev_warn(d, ...)	lx_dev_printk(4, d, __VA_ARGS__)
#define dev_notice(d, ...)	lx_dev_printk(5, d, __VA_ARGS__)
#define dev_info(d, ...)	lx_dev_printk(6, d, __VA_ARGS__)
#define dev_dbg(d, ...)		lx_dev_printk(7, d, __VA_ARGS__)
#define lx_once(x)		({ static int o_; if (!o_) { o_ = 1; x; } })
#define dev_err_once(d, ...)	lx_once(dev_err(d, __VA_ARGS__))
#define dev_warn_once(d, ...)	lx_once(dev_warn(d, __VA_ARGS__))
#define dev_info_once(d, ...)	lx_once(dev_info(d, __VA_ARGS__))
int	lx_ratelimit(void);
#define dev_err_ratelimited(d, ...)	do { if (lx_ratelimit()) dev_err(d, __VA_ARGS__); } while (0)
#define dev_warn_ratelimited(d, ...)	do { if (lx_ratelimit()) dev_warn(d, __VA_ARGS__); } while (0)
#define dev_info_ratelimited(d, ...)	do { if (lx_ratelimit()) dev_info(d, __VA_ARGS__); } while (0)
#define dev_dbg_ratelimited(d, ...)	dev_dbg(d, __VA_ARGS__)
#define dev_err_probe(d, e, ...)	({ dev_err(d, __VA_ARGS__); (e); })
#define dev_WARN_ONCE(d, c, ...)	WARN_ONCE(c, __VA_ARGS__)

#define device_set_wakeup_enable(d, e)	0
#define device_set_wakeup_capable(d, e)	do { } while (0)
#define device_init_wakeup(d, e)	0
#define device_wakeup_enable(d)		0
#define device_can_wakeup(d)		false
#define device_may_wakeup(d)		false
#define device_lock(d)			do { } while (0)
#define device_unlock(d)		do { } while (0)
#define device_get_mac_address(d, a)	(-ENOENT)
#define device_property_read_u32(d, n, v) (-ENOENT)
#define device_property_read_string(d, n, v) (-ENOENT)
#define device_release_driver(d)	do { } while (0)
int	 lx_pci_again(struct device *);
#define device_reprobe(d)		lx_pci_again(d)
#define device_create_file(d, a)	0
#define device_remove_file(d, a)	do { } while (0)
#define get_device(d)			(d)
#define put_device(d)			do { } while (0)
#define dev_of_node(d)			((struct device_node *)NULL)
#define dev_to_node(d)			(-1)
#define dev_set_name(d, ...)		0
#undef sysfs_create_group
#undef sysfs_remove_group
#undef sysfs_create_link
#undef sysfs_remove_link
#undef kobject_uevent_env
#define sysfs_create_group(k, g)	0
#define sysfs_remove_group(k, g)	do { } while (0)
#define sysfs_create_link(a, b, c)	0
#define sysfs_remove_link(a, b)		do { } while (0)
#define kobject_uevent_env(k, a, e)	0

#endif
