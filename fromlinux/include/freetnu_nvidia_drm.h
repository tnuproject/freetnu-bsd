/*
 * FreeTNU: compatibility glue included before every nvidia-drm C file.
 * Bridges Linux kernel primitives expected by nvidia-drm to OpenBSD's DRM
 * headers in kernel/compat/bsd.
 * SPDX-License-Identifier: MIT
 */
#ifndef _FREETNU_NVIDIA_DRM_H
#define _FREETNU_NVIDIA_DRM_H

#include <freetnu_linux.h>
#include <linux/idr.h>
#include <linux/scatterlist.h>
#include <linux/sched.h>
#include <linux/uaccess.h>
#include <linux/wait.h>
#include <linux/workqueue.h>
#include <linux/delay.h>
#include <linux/dma-fence.h>
#include <linux/dma-fence-array.h>
#include <linux/dma-fence-chain.h>
#include <linux/dma-resv.h>
#include <linux/dma-buf.h>
#include <linux/sync_file.h>
#include <linux/kconfig.h>
#include <linux/vmalloc.h>
#include <linux/refcount.h>
#include <linux/iosys-map.h>
#include <drm/drm_print.h>
#include <drm/drm_probe_helper.h>
#include <drm/drm_atomic_uapi.h>
#include <drm/drm_color_mgmt.h>

#ifndef NV_VERSION_STRING
#define NV_VERSION_STRING "620.85.02"
#endif

/* Linux error code aliases not in OpenBSD errno.h */
#ifndef ENOTSUPP
#define ENOTSUPP EOPNOTSUPP
#endif

/* ioremap / iounmap via linux_drm.c */
void __iomem *freetnu_ioremap(phys_addr_t, size_t);
void freetnu_iounmap(volatile void __iomem *);
#ifndef ioremap_wc
#define ioremap_wc(pa, len)	freetnu_ioremap_wc((pa), (len))
#endif
#ifndef iounmap
#define iounmap(va)		freetnu_iounmap(va)
#endif

/* OpenBSD's spinlock is struct mutex; provide spin_is_locked as expression */
#ifndef spin_is_locked
#define spin_is_locked(lock)	((lock)->mtx_owner != NULL)
#endif

/* Linux _IOC_SIZE -> BSD IOCPARM_LEN */
#ifndef _IOC_SIZE
#define _IOC_SIZE(cmd)		IOCPARM_LEN(cmd)
#endif

/* strcpy for nvidia-drm-connector.c */
static inline char *
strcpy(char *dst, const char *src)
{
	char *r = dst;
	while ((*dst++ = *src++) != '\0')
		;
	return (r);
}

/* Timer deletion for nvidia-drm-fence.c */
#define nv_timer_delete_sync(t)	timeout_del_barrier(t)

/* Linux DRM_UNLOCKED was removed in 6.8; nvidia-drm still passes it in flags */
#ifndef DRM_UNLOCKED
#define DRM_UNLOCKED 0
#endif

/* Stub types for non-Linux mmap declarations in headers (vm_fault_t is in uvm_extern.h) */
struct vm_area_struct;
struct vm_fault;
struct vm_operations_struct;

/* page_to_pfn on OpenBSD struct vm_page */
#ifndef page_to_pfn
#define page_to_pfn(pg)		(VM_PAGE_TO_PHYS(pg) >> PAGE_SHIFT)
#endif

/* OpenBSD's drm_atomic_state_free is drm_atomic_state_put */
#ifndef drm_atomic_state_free
#define drm_atomic_state_free	drm_atomic_state_put
#endif

/* pm_vt_switch_required is a no-op on FreeTNU */
static inline void
pm_vt_switch_required(struct device *dev, bool required)
{
	(void)dev;
	(void)required;
}

/* OpenBSD DRM core has no drm_client_setup_with_fourcc; we handle fbdev */
struct rasops_info *nv_drm_freetnu_rasops(struct drm_device *dev);

#endif /* _FREETNU_NVIDIA_DRM_H */
