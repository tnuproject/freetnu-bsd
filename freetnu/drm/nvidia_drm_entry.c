/*
 * FreeTNU glue for NVIDIA's nvidia-drm kernel module (MIT).
 *
 * Bridges nvidia-drm to:
 *  - OpenBSD's autoconf and drm_attach_pci() (via drm.kmod / linux_drm.c)
 *  - OpenBSD's UVM fault/mmap path (gem_fault / udv_attach_drm)
 *  - FreeTNU's console framebuffer takeover (fbdev_probe -> rasops_init)
 *  - FreeTNU's OS primitives (nvidia-drm-os-interface.h)
 *  - nvidia.kmod's DMA-BUF / SGT import callbacks (via compat/nvidia.rs)
 *
 * SPDX-License-Identifier: MIT
 */
#include <sys/param.h>
#include <sys/systm.h>
#include <sys/device.h>
#include <sys/fcntl.h>
#include <sys/filedesc.h>
#include <sys/malloc.h>
#include <sys/proc.h>
#include <sys/task.h>
#include <sys/timeout.h>
#include <uvm/uvm_extern.h>
#include <uvm/uvm.h>
#include <uvm/uvm_page.h>
#include <uvm/uvm_fault.h>
#include <machine/bus.h>
#include <machine/pmap.h>
#include <dev/pci/pcireg.h>
#include <dev/pci/pcivar.h>
#include <dev/wscons/wsconsio.h>
#include <dev/wscons/wsdisplayvar.h>
#include <dev/rasops/rasops.h>

#include <linux/dma-buf.h>
#include <linux/pci.h>
#include <linux/scatterlist.h>
#include <linux/sync_file.h>
#include <drm/clients/drm_client_setup.h>
#include <drm/drm_device.h>
#include <drm/drm_drv.h>
#include <drm/drm_fb_helper.h>
#include <drm/drm_file.h>
#include <drm/drm_fourcc.h>
#include <drm/drm_framebuffer.h>
#include <drm/drm_gem.h>
#include <drm/drm_prime.h>
#include <drm/drm_vma_manager.h>

#include "gfx.h"
#include "linux_drm.h"

#include "nvidia-drm.h"
#include "nvidia-drm-drv.h"
#include "nvidia-drm-fb.h"
#include "nvidia-drm-gem.h"
#include "nvidia-drm-gem-dma-buf.h"
#include "nvidia-drm-gem-nvkms-memory.h"
#include "nvidia-drm-gem-user-memory.h"
#include "nvidia-drm-os-interface.h"
#include "nvidia-drm-priv.h"

/* Exported by kernel/src/compat/nvidia.rs */
extern int freetnu_nv_user_page(uint64_t va, int write, uint64_t *pa);
extern void freetnu_nv_user_unpin(uint64_t pa);
extern void freetnu_nv_set_drm_dma_ops(const void *ops);

/* Exported by drm.kmod (drm_gem.c) */
extern const struct uvm_pagerops drm_pgops;

/* ---- Module parameters (modeset=1, fbdev=1, vblank=0 matching upstream Linux default) ---- */
bool nv_drm_modeset_module_param = true;
bool nv_drm_fbdev_module_param = true;
bool nv_drm_vblank_module_param = false;
#if defined(NV_DRM_HAS_COLOROP)
bool nv_drm_color_pipeline_module_param = false;
#endif

/* ---- OS interface (replaces nvidia-drm-os-interface.c) ---- */

void *
nv_drm_calloc(size_t nmemb, size_t size)
{
	size_t total = nmemb * size;

	if (nmemb != 0 && total / nmemb != size)
		return (NULL);
	return (kzalloc(total, GFP_KERNEL));
}

void
nv_drm_free(void *ptr)
{
	if (IS_ERR(ptr))
		return;
	kfree(ptr);
}

void
nv_drm_write_combine_flush(void)
{
	__asm__ volatile("sfence" ::: "memory");
}

int
nv_drm_lock_user_pages(unsigned long address, unsigned long pages_count,
    struct vm_page ***pages)
{
	struct vm_page **list;
	unsigned long i;
	uint64_t pa;

	if (pages_count == 0)
		return (-EINVAL);
	list = nv_drm_calloc(pages_count, sizeof(*list));
	if (list == NULL)
		return (-ENOMEM);
	for (i = 0; i < pages_count; i++) {
		if (!freetnu_nv_user_page(address + (i << PAGE_SHIFT), 1, &pa)) {
			while (i-- > 0)
				freetnu_nv_user_unpin(VM_PAGE_TO_PHYS(list[i]));
			nv_drm_free(list);
			return (-EFAULT);
		}
		list[i] = PHYS_TO_VM_PAGE(pa);
		if (list[i] == NULL) {
			freetnu_nv_user_unpin(pa);
			while (i-- > 0)
				freetnu_nv_user_unpin(VM_PAGE_TO_PHYS(list[i]));
			nv_drm_free(list);
			return (-EFAULT);
		}
	}
	*pages = list;
	return (0);
}

void
nv_drm_unlock_user_pages(unsigned long pages_count, struct vm_page **pages)
{
	unsigned long i;

	if (pages == NULL)
		return;
	for (i = 0; i < pages_count; i++) {
		if (pages[i] != NULL)
			freetnu_nv_user_unpin(VM_PAGE_TO_PHYS(pages[i]));
	}
	nv_drm_free(pages);
}

struct nv_vmap_entry {
	void			*addr;
	size_t			size;
	struct nv_vmap_entry	*next;
};
static struct nv_vmap_entry *nv_vmaps;

void *
nv_drm_vmap(struct vm_page **pages, unsigned long pages_count, bool cached)
{
	pgprot_t prot = cached ? PAGE_KERNEL : pgprot_noncached(PAGE_KERNEL);
	void *addr;
	struct nv_vmap_entry *e;

	addr = vmap(pages, pages_count, 0, prot);
	if (addr == NULL)
		return (NULL);
	e = nv_drm_calloc(1, sizeof(*e));
	if (e != NULL) {
		e->addr = addr;
		e->size = pages_count << PAGE_SHIFT;
		e->next = nv_vmaps;
		nv_vmaps = e;
	}
	return (addr);
}

void
nv_drm_vunmap(void *address)
{
	struct nv_vmap_entry **pp, *e;
	size_t size = 0;

	if (address == NULL)
		return;
	for (pp = &nv_vmaps; (e = *pp) != NULL; pp = &e->next) {
		if (e->addr == address) {
			*pp = e->next;
			size = e->size;
			nv_drm_free(e);
			break;
		}
	}
	if (size != 0)
		vunmap(address, size);
}

static void
nv_drm_work_run(void *arg)
{
	nv_drm_work *w = arg;

	w->callback(w->arg);
}

bool
nv_drm_workthread_init(nv_drm_workthread *worker, const char *name)
{
	worker->shutting_down = false;
	worker->tq = taskq_create(name, 1, IPL_TTY, TASKQ_MPSAFE);
	if (worker->tq == NULL)
		return (false);
	spin_lock_init(&worker->lock);
	return (true);
}

void
nv_drm_workthread_shutdown(nv_drm_workthread *worker)
{
	unsigned long flags;

	spin_lock_irqsave(&worker->lock, flags);
	worker->shutting_down = true;
	spin_unlock_irqrestore(&worker->lock, flags);
	if (worker->tq != NULL) {
		taskq_barrier(worker->tq);
		taskq_destroy(worker->tq);
		worker->tq = NULL;
	}
}

void
nv_drm_workthread_work_init(nv_drm_work *work, void (*callback)(void *),
    void *arg)
{
	work->callback = callback;
	work->arg = arg;
	task_set(&work->task, nv_drm_work_run, work);
}

int
nv_drm_workthread_add_work(nv_drm_workthread *worker, nv_drm_work *work)
{
	unsigned long flags;
	int ret = 0;

	spin_lock_irqsave(&worker->lock, flags);
	if (!worker->shutting_down && worker->tq != NULL)
		ret = task_add(worker->tq, &work->task);
	spin_unlock_irqrestore(&worker->lock, flags);
	return (ret);
}

static void
nv_drm_timer_fire(void *arg)
{
	nv_drm_timer *t = arg;

	t->callback(t);
}

void
nv_drm_timer_setup(nv_drm_timer *timer, void (*callback)(nv_drm_timer *))
{
	timer->callback = callback;
	timeout_set(&timer->kernel_timer, nv_drm_timer_fire, timer);
}

void
nv_drm_mod_timer(nv_drm_timer *timer, unsigned long timeout_native)
{
	long delta = (long)(timeout_native - jiffies);

	if (delta < 1)
		delta = 1;
	timeout_add_msec(&timer->kernel_timer, (int)delta);
}

unsigned long
nv_drm_timer_now(void)
{
	return (jiffies);
}

NvU64
nv_drm_get_time_since_boot_ms(void)
{
	return ((NvU64)jiffies * 1000 / HZ);
}

unsigned long
nv_drm_timeout_from_ms(NvU64 relative_timeout_ms)
{
	return (jiffies + msecs_to_jiffies(relative_timeout_ms));
}

int
nv_drm_create_sync_file(struct dma_fence *fence)
{
	struct sync_file *sync;
	struct proc *p = curproc;
	int fd, error;

	error = fdalloc(p, 0, &fd);
	if (error != 0)
		return (-error);
	sync = sync_file_create(fence);
	if (IS_ERR_OR_NULL(sync)) {
		fdremove(p->p_fd, fd);
		return (sync == NULL ? -ENOMEM : PTR_ERR(sync));
	}
	fdinsert(p->p_fd, fd, UF_EXCLOSE, sync->file);
	return (fd);
}

struct dma_fence *
nv_drm_sync_file_get_fence(int fd)
{
	return (sync_file_get_fence(fd));
}

void
nv_drm_yield(void)
{
	set_current_state(TASK_INTERRUPTIBLE);
	schedule_timeout(1);
}

/* ---- OpenBSD UVM mmap & fault for nvidia-drm GEM objects ---- */

struct uvm_object *
nv_drm_bsd_mmap(struct file *filp, vm_prot_t accessprot, voff_t off,
    vsize_t size)
{
	struct drm_file *priv = (void *)filp;
	struct drm_device *dev = priv->minor->dev;
	struct drm_gem_object *obj = NULL;
	struct drm_vma_offset_node *node;
	struct nv_drm_gem_object *nv_gem;
	int ret = 0;

	if (drm_dev_is_unplugged(dev))
		return (NULL);

	drm_vma_offset_lock_lookup(dev->vma_offset_manager);
	node = drm_vma_offset_exact_lookup_locked(dev->vma_offset_manager,
	    off >> PAGE_SHIFT, atop(round_page(size)));
	if (likely(node)) {
		obj = container_of(node, struct drm_gem_object, vma_node);
		if (!kref_get_unless_zero(&obj->refcount))
			obj = NULL;
	}
	drm_vma_offset_unlock_lookup(dev->vma_offset_manager);

	if (obj == NULL)
		return (NULL);

	if (!drm_vma_node_is_allowed(node, priv)) {
		drm_gem_object_put(obj);
		return (NULL);
	}

	nv_gem = to_nv_gem_object(obj);

	if (nv_gem->ops == &nv_gem_nvkms_memory_ops) {
		ret = nv_drm_gem_nvkms_prepare_mmap(
		    to_nv_nvkms_memory(nv_gem));
	} else if (nv_gem->ops == &__nv_gem_user_memory_ops) {
		ret = 0;
	} else if (nv_gem->ops == &__nv_gem_dma_buf_ops) {
		/* Imported dma-buf: delegate to its underlying file */
		if (obj->import_attach != NULL &&
		    obj->import_attach->dmabuf != NULL &&
		    obj->import_attach->dmabuf->file != NULL) {
			uint64_t boff = off -
			    drm_vma_node_offset_addr(&obj->vma_node);
			void *uobj = freetnu_file_mmap(
			    obj->import_attach->dmabuf->file, accessprot,
			    &boff, size);
			drm_gem_object_put(obj);
			return (uobj);
		}
		ret = -EINVAL;
	} else {
		ret = -EINVAL;
	}

	if (ret != 0) {
		drm_gem_object_put(obj);
		return (NULL);
	}

	if (obj->uobj.pgops == NULL)
		uvm_obj_init(&obj->uobj, &drm_pgops, 1);

	/* Return obj->uobj with the refcount taken above (released on unmap) */
	return (&obj->uobj);
}

int
nv_drm_bsd_gem_fault(struct drm_gem_object *obj, struct uvm_faultinfo *ufi,
    off_t off, vaddr_t va, vm_page_t *pps, int npages, int centeridx,
    vm_prot_t access, int flags)
{
	struct nv_drm_gem_object *nv_gem = to_nv_gem_object(obj);
	struct vm_map_entry *entry = ufi->entry;
	unsigned long page_offset, total_pages;
	int i, n, error = 0;

	off -= drm_vma_node_offset_addr(&obj->vma_node);
	if (off < 0 || (uint64_t)off >= obj->size) {
		uvmfault_unlockall(ufi, NULL, &obj->uobj);
		return (EINVAL);
	}

	page_offset = atop(off);
	total_pages = atop(obj->size);

	if (nv_gem->ops == &nv_gem_nvkms_memory_ops) {
		struct nv_drm_gem_nvkms_memory *mem =
		    to_nv_nvkms_memory(nv_gem);

		n = MIN(16, (int)(total_pages - page_offset));
		for (i = 0; i < n && va + ptoa(i) < entry->end; i++) {
			paddr_t pa;

			if (mem->pages_count == 0) {
				if (!mem->physically_mapped) {
					error = EINVAL;
					break;
				}
				pa = (paddr_t)(uintptr_t)mem->pPhysicalAddress +
				    ptoa(page_offset + i);
				pa |= PMAP_WC;
			} else {
				if (page_offset + i >= mem->pages_count ||
				    mem->pages[page_offset + i] == NULL) {
					error = EINVAL;
					break;
				}
				pa = VM_PAGE_TO_PHYS(
				    mem->pages[page_offset + i]);
			}
			error = pmap_enter(ufi->orig_map->pmap, va + ptoa(i),
			    pa, entry->protection,
			    PMAP_CANFAIL | entry->protection);
			if (error != 0)
				break;
		}
		uvmfault_unlockall(ufi, NULL, &obj->uobj);
		return (i > 0 ? 0 : (error ? error : ENOMEM));
	}

	if (nv_gem->ops == &__nv_gem_user_memory_ops) {
		struct nv_drm_gem_user_memory *umem =
		    to_nv_user_memory(nv_gem);

		n = MIN(16, (int)(umem->pages_count - page_offset));
		for (i = 0; i < n && va + ptoa(i) < entry->end; i++) {
			paddr_t pa;

			if (umem->pages[page_offset + i] == NULL) {
				error = EINVAL;
				break;
			}
			pa = VM_PAGE_TO_PHYS(umem->pages[page_offset + i]);
			error = pmap_enter(ufi->orig_map->pmap, va + ptoa(i),
			    pa, entry->protection,
			    PMAP_CANFAIL | entry->protection);
			if (error != 0)
				break;
		}
		uvmfault_unlockall(ufi, NULL, &obj->uobj);
		return (i > 0 ? 0 : (error ? error : ENOMEM));
	}

	uvmfault_unlockall(ufi, NULL, &obj->uobj);
	return (EINVAL);
}

/* ---- Console framebuffer (fbdev) takeover ---- */

static const struct fb_ops nv_fb_ops = {
	.fb_set_par	= drm_fb_helper_set_par,
	.fb_blank	= drm_fb_helper_blank,
};

static const struct drm_fb_helper_funcs nv_fbdev_funcs = { NULL };

struct rasops_info *
nv_drm_freetnu_rasops(struct drm_device *dev)
{
	return (linux_card_of(dev->dev)->ro);
}

int
nv_drm_fbdev_probe(struct drm_fb_helper *h,
    struct drm_fb_helper_surface_size *sizes)
{
	struct drm_device *dev = h->dev;
	struct nv_drm_device *nv_dev = to_nv_device(dev);
	struct rasops_info *ro = nv_drm_freetnu_rasops(dev);
	struct NvKmsKapiAllocateMemoryParams allocParams;
	struct NvKmsKapiMemory *pMemory;
	struct nv_drm_gem_nvkms_memory *nv_nvkms_memory;
	struct drm_mode_fb_cmd2 cmd;
	struct drm_framebuffer *fb;
	uint8_t compressible = 0;
	uint32_t pitch;
	uint64_t size;
	void *vaddr;
	int ret;

	pitch = roundup(sizes->surface_width * 4, nv_dev->pitchAlignment);
	size = roundup((uint64_t)pitch * sizes->surface_height, PAGE_SIZE);

	nv_nvkms_memory = nv_drm_calloc(1, sizeof(*nv_nvkms_memory));
	if (nv_nvkms_memory == NULL)
		return (-ENOMEM);

	memset(&allocParams, 0, sizeof(allocParams));
	allocParams.layout = NvKmsSurfaceMemoryLayoutPitch;
	allocParams.type = NVKMS_KAPI_ALLOCATION_TYPE_SCANOUT;
	allocParams.size = size;
	allocParams.noDisplayCaching = true;
	allocParams.useVideoMemory = nv_dev->hasVideoMemory;
	allocParams.compressible = &compressible;

	pMemory = nvKms->allocateMemory(nv_dev->pDevice, &allocParams);
	if (pMemory == NULL) {
		nv_drm_free(nv_nvkms_memory);
		return (-ENOMEM);
	}

	mutex_init(&nv_nvkms_memory->map_lock);
	if (!nvKms->isVidmem(pMemory)) {
		NvU64 *pages = NULL;
		NvU32 numPages = 0, i;

		if (!nvKms->getMemoryPages(nv_dev->pDevice, pMemory,
		    &pages, &numPages)) {
			nvKms->freeMemory(nv_dev->pDevice, pMemory);
			nv_drm_free(nv_nvkms_memory);
			return (-ENOMEM);
		}
		for (i = 0; i < numPages; i++)
			pages[i] = (NvU64)(uintptr_t)PHYS_TO_VM_PAGE(
			    (paddr_t)pages[i]);
		nv_nvkms_memory->pages_count = numPages;
		nv_nvkms_memory->pages = (struct vm_page **)pages;
	}

	nv_drm_gem_object_init(nv_dev, &nv_nvkms_memory->base,
	    &nv_gem_nvkms_memory_ops, size, pMemory);

	vaddr = nv_drm_gem_prime_vmap(&nv_nvkms_memory->base.base);
	if (IS_ERR_OR_NULL(vaddr)) {
		ret = vaddr == NULL ? -ENOMEM : PTR_ERR(vaddr);
		nv_drm_gem_object_unreference_unlocked(&nv_nvkms_memory->base);
		return (ret);
	}

	memset(&cmd, 0, sizeof(cmd));
	cmd.width = sizes->surface_width;
	cmd.height = sizes->surface_height;
	cmd.pixel_format = DRM_FORMAT_XRGB8888;
	cmd.pitches[0] = pitch;

	fb = nv_drm_framebuffer_create_for_gem(dev,
	    drm_format_info(DRM_FORMAT_XRGB8888), &cmd,
	    &nv_nvkms_memory->base.base);
	/* fb now holds its own reference to the GEM object */
	nv_drm_gem_object_unreference_unlocked(&nv_nvkms_memory->base);
	if (IS_ERR(fb))
		return (PTR_ERR(fb));

	h->funcs = &nv_fbdev_funcs;
	h->fb = fb;
	h->info->fbops = &nv_fb_ops;
	drm_fb_helper_fill_info(h->info, h, sizes);

	if (ro != NULL) {
		ro->ri_bits = vaddr;
		ro->ri_depth = 32;
		ro->ri_stride = pitch;
		ro->ri_width = cmd.width;
		ro->ri_height = cmd.height;
		memset(ro->ri_bits, 0, (size_t)pitch * cmd.height);
	}
	return (0);
}

/* ---- DMA-BUF / SGT bridge for nvidia.kmod (compat/nvidia/freetnu/nv.c) ---- */

struct nv_drm_dma_ops {
	int	(*sgt_to_pages)(void *sgt, uint64_t *pa, uint64_t count);
	int	(*import_sgt)(void *sgt, void *gem);
	void	(*release_sgt)(void *sgt, void *gem);
	int	(*import_dma_buf)(void *dmabuf, uint32_t *size, void **sgt_out,
		    void **priv_out);
	int	(*import_from_fd)(int32_t fd, uint32_t *size, void **sgt_out,
		    void **priv_out);
	void	(*release_dma_buf)(void *priv);
};

struct nv_imported_dmabuf {
	struct dma_buf	*dmabuf;
	struct sg_table	*sgt;
};

static int
dma_sgt_to_pages(void *sgt_ptr, uint64_t *pa, uint64_t count)
{
	struct sg_table *sgt = sgt_ptr;
	struct scatterlist *sg;
	uint64_t idx = 0;
	unsigned int i;

	if (sgt == NULL || pa == NULL)
		return (-EINVAL);
	for_each_sg(sgt->sgl, sg, sgt->nents, i) {
		struct vm_page *pg = sg_page(sg);
		unsigned int len = sg->length;
		unsigned int off = 0;

		if (pg == NULL)
			return (-EINVAL);
		while (off < len && idx < count) {
			pa[idx++] = VM_PAGE_TO_PHYS(pg) + off;
			off += PAGE_SIZE;
		}
	}
	return (idx == count ? 0 : -EINVAL);
}

static int
dma_import_sgt(void *sgt, void *gem)
{
	if (sgt == NULL || gem == NULL)
		return (-EINVAL);
	drm_gem_object_get((struct drm_gem_object *)gem);
	return (0);
}

static void
dma_release_sgt(void *sgt, void *gem)
{
	if (gem != NULL)
		drm_gem_object_put((struct drm_gem_object *)gem);
}

static int
dma_import_dma_buf(void *dmabuf_ptr, uint32_t *size, void **sgt_out,
    void **priv_out)
{
	struct dma_buf *dmabuf = dmabuf_ptr;
	struct drm_gem_object *obj;
	struct sg_table *sgt;
	struct nv_imported_dmabuf *imp;

	if (dmabuf == NULL || dmabuf->priv == NULL)
		return (-EINVAL);
	obj = dmabuf->priv;
	if (obj->funcs == NULL || obj->funcs->get_sg_table == NULL)
		return (-2);
	sgt = obj->funcs->get_sg_table(obj);
	if (IS_ERR_OR_NULL(sgt))
		return (-2);
	imp = nv_drm_calloc(1, sizeof(*imp));
	if (imp == NULL) {
		sg_free_table(sgt);
		kfree(sgt);
		return (-ENOMEM);
	}
	get_dma_buf(dmabuf);
	imp->dmabuf = dmabuf;
	imp->sgt = sgt;
	*size = (uint32_t)dmabuf->size;
	*sgt_out = sgt;
	*priv_out = imp;
	return (0);
}

static int
dma_import_from_fd(int32_t fd, uint32_t *size, void **sgt_out, void **priv_out)
{
	struct dma_buf *dmabuf;
	int ret;

	dmabuf = dma_buf_get(fd);
	if (IS_ERR(dmabuf))
		return (PTR_ERR(dmabuf));
	ret = dma_import_dma_buf(dmabuf, size, sgt_out, priv_out);
	dma_buf_put(dmabuf);
	return (ret);
}

static void
dma_release_dma_buf(void *priv)
{
	struct nv_imported_dmabuf *imp = priv;

	if (imp == NULL)
		return;
	if (imp->sgt != NULL) {
		sg_free_table(imp->sgt);
		kfree(imp->sgt);
	}
	if (imp->dmabuf != NULL)
		dma_buf_put(imp->dmabuf);
	nv_drm_free(imp);
}

static const struct nv_drm_dma_ops freetnu_nv_drm_dma_ops = {
	.sgt_to_pages	= dma_sgt_to_pages,
	.import_sgt	= dma_import_sgt,
	.release_sgt	= dma_release_sgt,
	.import_dma_buf	= dma_import_dma_buf,
	.import_from_fd	= dma_import_from_fd,
	.release_dma_buf = dma_release_dma_buf,
};

/* ---- OpenBSD autoconf attach for nvidia-drm ---- */

#define MAX_NV_GPUS 16
static struct NvKmsKapiGpuInfo discovered_gpus[MAX_NV_GPUS];
static int num_discovered_gpus;

static void
collect_gpu(const struct NvKmsKapiGpuInfo *info)
{
	if (num_discovered_gpus < MAX_NV_GPUS)
		discovered_gpus[num_discovered_gpus++] = *info;
}

static const struct NvKmsKapiGpuInfo *
find_gpu_for_pa(const struct pci_attach_args *pa)
{
	int i;

	for (i = 0; i < num_discovered_gpus; i++) {
		if (discovered_gpus[i].gpuInfo.pci_info.bus == pa->pa_bus &&
		    discovered_gpus[i].gpuInfo.pci_info.slot == pa->pa_device &&
		    discovered_gpus[i].gpuInfo.pci_info.function == pa->pa_function)
			return (&discovered_gpus[i]);
	}
	return (NULL);
}

struct nvidia_drm_softc {
	struct device		sc_dev;		/* must be first */
	struct drm_device	drm;
	struct linux_card	card;
	struct pci_attach_args	pa;
	struct rasops_info	ro;
	bool			running;
};

static int
nvidia_drm_match(struct device *parent, void *match, void *aux)
{
	struct pci_attach_args *pa = aux;

	if (PCI_VENDOR(pa->pa_id) != 0x10de ||
	    PCI_CLASS(pa->pa_class) != PCI_CLASS_DISPLAY)
		return (0);
	return (find_gpu_for_pa(pa) != NULL ? 20 : 0);
}

static void
nvidia_drm_attach(struct device *parent, struct device *self, void *aux)
{
	struct nvidia_drm_softc *sc = (struct nvidia_drm_softc *)self;
	const struct NvKmsKapiGpuInfo *gpu_info;
	struct drm_device *dev;
	int error;

	sc->pa = *(struct pci_attach_args *)aux;
	sc->card.pa = &sc->pa;
	sc->card.dev = self;
	sc->card.ro = &sc->ro;
	printf("\n");

	gpu_info = find_gpu_for_pa(&sc->pa);
	if (gpu_info == NULL) {
		printf("%s: GPU not registered with nvidia-modeset\n",
		    self->dv_xname);
		return;
	}

	dev = drm_attach_pci(nv_drm_get_driver(), &sc->pa, 0,
	    linux_card_primary(&sc->pa), self, &sc->drm);
	if (dev == NULL) {
		printf("%s: drm_attach_pci failed\n", self->dv_xname);
		return;
	}
	sc->card.drm = dev;
	sc->card.pdev = dev->pdev;
	linux_card_add(&sc->card);

	error = nv_drm_attach_freetnu_device(dev, gpu_info);
	if (error != 0) {
		printf("%s: nvidia-drm device load failed (error %d)\n",
		    self->dv_xname, -error);
		return;
	}

	sc->running = true;

	if (nv_drm_fbdev_module_param &&
	    drm_core_check_feature(dev, DRIVER_MODESET)) {
		drm_client_setup(dev, NULL);
		linux_card_console(&sc->card);
	}
}

static int
nvidia_drm_activate(struct device *self, int act)
{
	struct nvidia_drm_softc *sc = (struct nvidia_drm_softc *)self;

	if (!sc->running)
		return (0);
	switch (act) {
	case DVACT_QUIESCE:
		nv_drm_suspend_resume(true);
		return (0);
	case DVACT_WAKEUP:
		nv_drm_suspend_resume(false);
		return (0);
	}
	return (0);
}

static const struct cfattach nvidia_drm_ca = {
	sizeof(struct nvidia_drm_softc), nvidia_drm_match, nvidia_drm_attach,
	NULL, nvidia_drm_activate
};
static struct cfdriver nvidia_drm_cd = { NULL, "nvidia-drm", DV_DULL };

int
kmod_init(void)
{
	int rc;

	rc = nv_drm_init();
	if (rc != 0) {
		printf("nvidia-drm: nv_drm_init failed (%d)\n", rc);
		return (-rc > 0 ? -rc : EIO);
	}

	freetnu_nv_set_drm_dma_ops(&freetnu_nv_drm_dma_ops);

	num_discovered_gpus = 0;
	nvKms->enumerateGpus(collect_gpu);
	if (num_discovered_gpus == 0) {
		printf("nvidia-drm: no GPUs reported by nvidia-modeset\n");
		return (ENXIO);
	}

	return (freetnu_gfx_attach(&nvidia_drm_ca, &nvidia_drm_cd,
	    "nvidia-drm"));
}
