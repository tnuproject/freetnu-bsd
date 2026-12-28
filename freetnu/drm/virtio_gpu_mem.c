/*
 * The memory of the virtio-gpu driver (fromlinux/virtio): objects in
 * ordinary memory, objects of the host that are seen through a window of the
 * card, and what a program may have of both. It stands in for three files of
 * Linux that are under the GPL and is written from the virtio specification
 * (1.2, 5.7) and from what the driver calls.
 *
 * Everything here runs with the kernel lock held.
 */
#include <sys/param.h>
#include <sys/systm.h>
#include <sys/malloc.h>
#include <sys/sched.h>

#include <uvm/uvm_extern.h>

#include <linux/iosys-map.h>
#include <drm/drm_gem.h>
#include <drm/drm_mm.h>
#include <drm/drm_vma_manager.h>

#include <freetnu.h>
#include "gfx.h"
#include "virtgpu_drv.h"

/* sizes that are tried for a piece of an object, in pages */
static const unsigned int sizes[] = { 512, 16, 1 };

/* ---- what a program may have ---- */

/*
 * The running program's, with a reference; NULL: no memory. It is the one that
 * asks that pays, not the one that opened the card: logind opens it for the
 * desktop.
 */
static struct virtio_gpu_account *
account_mine(struct virtio_gpu_device *vgdev)
{
	struct virtio_gpu_account *a, *new = NULL;
	uint64_t program = freetnu_gfx_program();

	for (;;) {
		list_for_each_entry(a, &vgdev->accounts, all) {
			if (a->program == program) {
				kfree(new);
				a->refs++;
				return (a);
			}
		}
		if (new != NULL)
			break;
		/* (this may sleep: another thread may have made one) */
		new = kzalloc(sizeof(*new), GFP_KERNEL);
		if (new == NULL)
			return (NULL);
	}
	new->program = program;
	new->refs = 1;
	list_add(&new->all, &vgdev->accounts);
	return (new);
}

static void
account_put(struct virtio_gpu_account *a)
{
	if (--a->refs == 0) {
		list_del(&a->all);
		kfree(a);
	}
}

/*
 * May a program that has `mine' of something take `more', when all programs
 * have `all' and `most' is there for them? At most twice what is left then:
 * alone it gets two thirds, and however many come, there is some for the next.
 */
static bool
fair(size_t mine, size_t all, size_t most, size_t more)
{
	return (more <= most && all + more <= most &&
	    mine + more <= 2 * (most - all - more));
}

/*
 * The memory cannot be swapped out: the programs get three quarters of it
 * (one alone half), and nobody the last of it.
 */
static bool
affordable(struct virtio_gpu_device *vgdev, struct virtio_gpu_account *a,
    size_t pages)
{
	size_t total, avail, spare;

	freetnu_gfx_memory(&total, &avail);
	spare = MIN(total / 16, atop(256 << 20));
	return (avail > spare && pages <= avail - spare &&
	    fair(a != NULL ? a->pages : 0, vgdev->mem_pages, total / 4 * 3,
	    pages));
}

/*
 * Work with a fence may take as long as the program likes, and the queue to
 * the host is everybody's: programs get three quarters of its places for such
 * work, shared out like the memory. The rest is for what is answered at once.
 */
static bool
my_turn(struct virtio_gpu_device *vgdev, struct virtio_gpu_account *a,
    size_t bytes)
{
	return (fair(a->fenced, vgdev->fenced,
	    virtqueue_max_pieces(vgdev->ctrlq.vq) / 4 * 3, 1) &&
	    (bytes == 0 || fair(a->bytes, vgdev->fenced_bytes,
	    VIRTGPU_MAX_COMMANDS / 4 * 3, bytes)));
}

struct virtio_gpu_fence *
virtio_gpu_fence_turn(struct virtio_gpu_device *vgdev,
    struct virtio_gpu_fpriv *f, uint64_t context, uint32_t ring, size_t bytes)
{
	struct virtio_gpu_account *a = account_mine(vgdev);
	struct virtio_gpu_fence *fence;
	int error = 0;

	if (a == NULL)
		return (ERR_PTR(-ENOMEM));
	if (!my_turn(vgdev, a, bytes)) {
		virtio_gpu_notify(vgdev);
		error = wait_event_interruptible(vgdev->ctrlq.ack_queue,
		    virtio_gpu_alive(vgdev, f) != 0 ||
		    my_turn(vgdev, a, bytes));
	}
	if (error == 0)
		error = virtio_gpu_alive(vgdev, f);
	if (error) {
		account_put(a);
		return (ERR_PTR(error));
	}
	/* (before anything that sleeps) */
	a->fenced++;
	vgdev->fenced++;
	a->bytes += bytes;
	vgdev->fenced_bytes += bytes;
	fence = virtio_gpu_fence_alloc(vgdev, context, ring);
	if (fence == NULL) {
		virtio_gpu_turn_over(vgdev, a, bytes);
		return (ERR_PTR(-ENOMEM));
	}
	fence->acct = a;
	fence->bytes = bytes;
	return (fence);
}

void
virtio_gpu_turn_over(struct virtio_gpu_device *vgdev,
    struct virtio_gpu_account *a, size_t bytes)
{
	a->fenced--;
	vgdev->fenced--;
	a->bytes -= bytes;
	vgdev->fenced_bytes -= bytes;
	account_put(a);
	wake_up_all(&vgdev->ctrlq.ack_queue);
}

/* ---- objects in ordinary memory ---- */

struct drm_gem_shmem_object *
drm_gem_shmem_create(struct drm_device *dev, size_t size)
{
	struct drm_gem_shmem_object *shmem;
	struct drm_gem_object *obj;
	int error;

	obj = dev->driver->gem_create_object(dev, size);
	if (IS_ERR(obj))
		return (ERR_CAST(obj));
	shmem = container_of(obj, struct drm_gem_shmem_object, base);
	drm_gem_private_object_init(dev, obj, size);
	error = drm_gem_create_mmap_offset(obj);
	if (error) {
		drm_gem_shmem_free(shmem);
		return (ERR_PTR(error));
	}
	return (shmem);
}

static void
free_pieces(struct drm_gem_shmem_object *shmem)
{
	unsigned int i;

	for (i = 0; i < shmem->npieces; i++)
		freetnu_contig_free(shmem->pieces[i].pa,
		    shmem->pieces[i].pages);
	free(shmem->pieces, M_DRM, shmem->room * sizeof(*shmem->pieces));
	shmem->pieces = NULL;
	shmem->npieces = shmem->room = 0;
}

void
drm_gem_shmem_free(struct drm_gem_shmem_object *shmem)
{
	free_pieces(shmem);
	drm_gem_object_release(&shmem->base);
	/* (the object begins with it: virtio_gpu_create_object) */
	kfree(shmem);
}

/* one more piece; one that follows the last in memory becomes part of it */
static int
add_piece(struct drm_gem_shmem_object *shmem, paddr_t pa, unsigned int first,
    unsigned int pages)
{
	struct drm_gem_shmem_piece *p, *last;
	unsigned int room;

	last = shmem->npieces > 0 ? &shmem->pieces[shmem->npieces - 1] : NULL;
	if (last != NULL && last->pa + ptoa((paddr_t)last->pages) == pa) {
		last->pages += pages;
		return (0);
	}
	if (shmem->npieces == VIRTGPU_MAX_ENTRIES)
		return (-ENOMEM);
	if (shmem->npieces == shmem->room) {
		room = MAX(shmem->room * 2, 16);
		p = mallocarray(room, sizeof(*p), M_DRM,
		    M_WAITOK | M_CANFAIL);
		if (p == NULL)
			return (-ENOMEM);
		if (shmem->pieces != NULL)
			memcpy(p, shmem->pieces,
			    shmem->npieces * sizeof(*p));
		free(shmem->pieces, M_DRM,
		    shmem->room * sizeof(*shmem->pieces));
		shmem->pieces = p;
		shmem->room = room;
	}
	p = &shmem->pieces[shmem->npieces++];
	p->pa = pa;
	p->first = first;
	p->pages = pages;
	return (0);
}

static int
fill_object(struct drm_gem_shmem_object *shmem, bool contig)
{
	unsigned int done = 0, all = atop(shmem->base.size), n, i = 0, step;
	paddr_t pa;
	int error;

	if (contig) {
		pa = freetnu_contig_alloc(all, 1, ~0ULL);
		if (pa == 0)
			return (-ENOMEM);
		memset(freetnu_phystov(pa), 0, ptoa((size_t)all));
		error = add_piece(shmem, pa, 0, all);
		if (error)
			freetnu_contig_free(pa, all);
		return (error);
	}
	while (done < all) {
		n = sizes[i];
		if (n > all - done && i + 1 < nitems(sizes)) {
			i++;
			continue;
		}
		pa = freetnu_contig_alloc(n, n, ~0ULL);
		if (pa == 0) {
			/* memory in blocks is used up first */
			if (++i == nitems(sizes))
				return (-ENOMEM);
			continue;
		}
		/* what was in it is nobody's business, nor the host's */
		memset(freetnu_phystov(pa), 0, ptoa((size_t)n));
		error = add_piece(shmem, pa, done, n);
		if (error) {
			freetnu_contig_free(pa, n);
			return (error);
		}
		step = done / 512;
		done += n;
		/* (others wait for the kernel lock meanwhile) */
		if (done / 512 != step && freetnu_can_sleep())
			sched_pause(yield);
	}
	return (0);
}

/* Count an object as the program's and give it its memory. */
int
virtio_gpu_object_pay(struct virtio_gpu_device *vgdev,
    struct virtio_gpu_object *bo, const struct virtio_gpu_object_params *params)
{
	struct virtio_gpu_account *a = NULL;
	size_t pages = atop(params->size);
	int error;

	bo->params = *params;
	bo->params.size = 0;
	/* (the console's picture is nobody's) */
	if (!params->contig && (a = account_mine(vgdev)) == NULL)
		return (-ENOMEM);
	if (!affordable(vgdev, a, pages) || (a != NULL &&
	    (a->objects >= VIRTGPU_MAX_OBJECTS ||
	    !freetnu_gfx_charge(a->program, pages)))) {
		if (a != NULL)
			account_put(a);
		return (-ENOMEM);
	}
	bo->params.size = params->size;
	vgdev->mem_pages += pages;
	if (a != NULL) {
		bo->acct = a;
		a->objects++;
		a->pages += pages;
	}
	error = fill_object(&bo->base, params->contig);
	if (error)
		virtio_gpu_object_unpay(bo);
	return (error);
}

void
virtio_gpu_object_unpay(struct virtio_gpu_object *bo)
{
	struct virtio_gpu_device *vgdev = bo->base.base.dev->dev_private;
	struct virtio_gpu_account *a = bo->acct;
	size_t pages = atop(bo->params.size);

	bo->params.size = 0;
	vgdev->mem_pages -= pages;
	if (a != NULL) {
		freetnu_gfx_charge(a->program, -(int64_t)pages);
		a->objects--;
		a->pages -= pages;
		bo->acct = NULL;
		account_put(a);
	}
}

/* The list of an object's pieces, the way the host reads it. */
int
virtio_gpu_object_entries(struct virtio_gpu_device *vgdev,
    struct virtio_gpu_object *bo, struct virtio_gpu_mem_entry **ents,
    unsigned int *nents)
{
	struct drm_gem_shmem_object *shmem = &bo->base;
	struct virtio_gpu_mem_entry *e;
	unsigned int i;

	e = virtio_gpu_data_alloc(vgdev, shmem->npieces * sizeof(*e));
	if (e == NULL)
		return (-ENOMEM);
	for (i = 0; i < shmem->npieces; i++) {
		e[i].addr = cpu_to_le64(shmem->pieces[i].pa);
		e[i].length = cpu_to_le32(ptoa(shmem->pieces[i].pages));
		e[i].padding = 0;
	}
	*ents = e;
	*nents = shmem->npieces;
	return (0);
}

int
drm_gem_shmem_object_vmap(struct drm_gem_object *obj, struct iosys_map *map)
{
	struct drm_gem_shmem_object *shmem =
	    container_of(obj, struct drm_gem_shmem_object, base);

	if (shmem->npieces != 1)
		return (-EOPNOTSUPP);
	iosys_map_set_vaddr(map, freetnu_phystov(shmem->pieces[0].pa));
	return (0);
}

void
drm_gem_shmem_object_vunmap(struct drm_gem_object *obj, struct iosys_map *map)
{
}

/* the pages come one after the other, when they are touched */
int
drm_gem_shmem_object_mmap(struct drm_gem_object *obj, vm_prot_t prot,
    voff_t off, vsize_t size)
{
	return (0);
}

/* ---- a page fault in a program's mapping ---- */

/* the piece with a page of the object */
static struct drm_gem_shmem_piece *
piece_of(struct drm_gem_shmem_object *shmem, unsigned int page)
{
	unsigned int lo = 0, hi = shmem->npieces, mid;

	while (hi - lo > 1) {
		mid = lo + (hi - lo) / 2;
		if (shmem->pieces[mid].first <= page)
			lo = mid;
		else
			hi = mid;
	}
	return (&shmem->pieces[lo]);
}

int
virtio_gpu_gem_fault(struct drm_gem_object *obj, struct uvm_faultinfo *ufi,
    off_t off, vaddr_t va, vm_page_t *pps, int npages, int centeridx,
    vm_prot_t access, int flags)
{
	struct virtio_gpu_object *bo = gem_to_virtio_gpu_obj(obj);
	struct virtio_gpu_object_vram *vram = to_virtio_gpu_vram(bo);
	struct vm_map_entry *entry = ufi->entry;
	struct drm_gem_shmem_piece *p;
	unsigned int page, i, n;
	int error = EINVAL, how = 0;
	paddr_t pa;

	off -= drm_vma_node_offset_addr(&obj->vma_node);
	if (off < 0 || off >= obj->size)
		goto out;
	page = atop(off);
	if (virtio_gpu_is_vram(bo)) {
		if (vram->map_state != STATE_OK || vram->forgotten)
			goto out;
		pa = vram->vram_node.start + ptoa((paddr_t)page);
		n = atop(obj->size) - page;
		switch (vram->map_info & VIRTIO_GPU_MAP_CACHE_MASK) {
		case VIRTIO_GPU_MAP_CACHE_UNCACHED:
			how = PMAP_NOCACHE;
			break;
		case VIRTIO_GPU_MAP_CACHE_WC:
			how = PMAP_WC;
			break;
		}
	} else {
		if (bo->base.npieces == 0)
			goto out;
		p = piece_of(&bo->base, page);
		KASSERT(page - p->first < p->pages);
		pa = p->pa + ptoa((paddr_t)(page - p->first));
		n = p->pages - (page - p->first);
	}
	/* a picture is written from end to end: the next ones too */
	n = MIN(n, 16);
	for (i = 0; i < n && va + ptoa(i) < entry->end; i++) {
		error = pmap_enter(ufi->orig_map->pmap, va + ptoa(i),
		    (pa + ptoa(i)) | how, entry->protection,
		    PMAP_CANFAIL | entry->protection);
		if (error)
			break;
	}
	if (i > 0)
		error = 0;
	else if (error == 0)
		error = EINVAL;
out:
	uvmfault_unlockall(ufi, NULL, &obj->uobj);
	return (error);
}

/* ---- the data of a request ---- */

/*
 * A request is at most as many pieces of memory as its queue has places, and
 * the kernel's own allocator only promises that a page is one. What has more
 * pages than that is taken in one piece.
 */
static bool
in_pages(struct virtio_gpu_device *vgdev, size_t size)
{
	/* one more for a start inside a page, two each for the question and
	 * the answer */
	return (atop(round_page(size)) + 5 <=
	    virtqueue_max_pieces(vgdev->ctrlq.vq));
}

void *
virtio_gpu_data_alloc(struct virtio_gpu_device *vgdev, size_t size)
{
	paddr_t pa;

	if (in_pages(vgdev, size))
		return (malloc(size, M_DRM, M_WAITOK | M_CANFAIL));
	pa = freetnu_contig_alloc(atop(round_page(size)), 1, ~0ULL);
	return (pa != 0 ? freetnu_phystov(pa) : NULL);
}

void
virtio_gpu_data_free(struct virtio_gpu_device *vgdev, void *data, size_t size)
{
	if (data == NULL)
		return;
	if (in_pages(vgdev, size))
		free(data, M_DRM, size);
	else
		freetnu_contig_free(freetnu_vtophys(data),
		    atop(round_page(size)));
}

/* a program's; the caller has looked at the size */
void *
virtio_gpu_data_user(struct virtio_gpu_device *vgdev, uint64_t from,
    size_t size)
{
	void *data;

	if (size == 0)
		return (NULL);
	data = virtio_gpu_data_alloc(vgdev, size);
	if (data == NULL)
		return (ERR_PTR(-ENOMEM));
	if (copyin((void *)from, data, size) != 0) {
		virtio_gpu_data_free(vgdev, data, size);
		return (ERR_PTR(-EFAULT));
	}
	return (data);
}

/* ---- memory of the host, seen through the card's window ---- */

/*
 * The host puts an object where we say, and the place can only be used
 * again when it has said that it took it away: before that a program with
 * another object there would see this one's. The place is taken when a
 * program first maps the object; many are never mapped.
 */
static void
vram_free_object(struct drm_gem_object *obj)
{
	struct virtio_gpu_object *bo = gem_to_virtio_gpu_obj(obj);
	struct virtio_gpu_object_vram *vram = to_virtio_gpu_vram(bo);
	struct virtio_gpu_device *vgdev = obj->dev->dev_private;

	if (!bo->created) {
		virtio_gpu_cleanup_object(bo);
		return;
	}
	/* what is asked here is answered in any order: the last one ends it */
	vram->ending = 1;
	if (vram->map_state == STATE_OK && !vram->forgotten) {
		vram->ending = 2;
		virtio_gpu_cmd_unmap(vgdev, bo);
	}
	virtio_gpu_cmd_unref_resource(vgdev, bo);
	virtio_gpu_notify(vgdev);
}

static int
vram_mmap(struct drm_gem_object *obj, vm_prot_t prot, voff_t off, vsize_t size)
{
	return (virtio_gpu_vram_map(gem_to_virtio_gpu_obj(obj)));
}

static const struct drm_gem_object_funcs vram_funcs = {
	.free	= vram_free_object,
	.open	= virtio_gpu_gem_object_open,
	.close	= virtio_gpu_gem_object_close,
	.export	= drm_gem_prime_export,
	.mmap	= vram_mmap,
	.vm_ops	= &drm_pgops,
};

bool
virtio_gpu_is_vram(struct virtio_gpu_object *bo)
{
	return (bo->base.base.funcs == &vram_funcs);
}

int
virtio_gpu_vram_create(struct virtio_gpu_device *vgdev,
    struct virtio_gpu_object_params *params, struct virtio_gpu_object **bop)
{
	struct virtio_gpu_account *a = account_mine(vgdev);
	struct virtio_gpu_object_vram *vram = NULL;
	struct virtio_gpu_object *bo;
	struct drm_gem_object *obj;
	int error;

	if (a == NULL)
		return (-ENOMEM);
	if (a->objects < VIRTGPU_MAX_OBJECTS)
		vram = kzalloc(sizeof(*vram), GFP_KERNEL);
	if (vram == NULL) {
		account_put(a);
		return (-ENOMEM);
	}
	bo = &vram->base;
	obj = &bo->base.base;
	INIT_LIST_HEAD(&bo->all);
	obj->funcs = &vram_funcs;
	params->size = round_page(params->size);
	drm_gem_private_object_init(vgdev->ddev, obj, params->size);
	bo->params = *params;
	bo->acct = a;
	a->objects++;
	error = drm_gem_create_mmap_offset(obj);
	if (error == 0)
		error = virtio_gpu_resource_id_get(vgdev, &bo->hw_res_handle);
	if (error) {
		vram->forgotten = true;
		virtio_gpu_vram_free(bo);
		return (error);
	}
	virtio_gpu_cmd_resource_create_blob(vgdev, bo, params, NULL, 0);
	list_add_tail(&bo->all, &vgdev->objects);
	*bop = bo;
	return (0);
}

static void
leave_window(struct virtio_gpu_device *vgdev,
    struct virtio_gpu_object_vram *vram)
{
	if (!drm_mm_node_allocated(&vram->vram_node))
		return;
	drm_mm_remove_node(&vram->vram_node);
	vram->base.acct->window -= vram->base.base.base.size;
	vgdev->window -= vram->base.base.base.size;
}

/* Have the host put it into the window, if it is not there; may sleep. */
int
virtio_gpu_vram_map(struct virtio_gpu_object *bo)
{
	struct virtio_gpu_object_vram *vram = to_virtio_gpu_vram(bo);
	struct drm_gem_object *obj = &bo->base.base;
	struct virtio_gpu_device *vgdev = obj->dev->dev_private;
	struct virtio_gpu_object_array *objs;
	int error;

	if ((bo->params.blob_flags & VIRTGPU_BLOB_FLAG_USE_MAPPABLE) == 0 ||
	    !vgdev->has_host_visible)
		return (-EINVAL);
	if (vram->forgotten || vgdev->lost)
		return (-EIO);
	if (!drm_mm_node_allocated(&vram->vram_node)) {
		if (vram->map_state == STATE_ERR)
			return (-EIO);
		if (!fair(bo->acct->window, vgdev->window,
		    vgdev->host_visible_region.len, obj->size))
			return (-ENOMEM);
		objs = virtio_gpu_array_alloc(1);
		if (objs == NULL)
			return (-ENOMEM);
		/* (64 KiB: the host's pages may be larger than ours) */
		error = drm_mm_insert_node_generic(&vgdev->host_visible_mm,
		    &vram->vram_node, obj->size, 64 << 10, 0, 0);
		if (error) {
			kfree(objs);
			return (-ENOMEM);
		}
		bo->acct->window += obj->size;
		vgdev->window += obj->size;
		virtio_gpu_array_add_obj(objs, obj);
		error = virtio_gpu_cmd_map(vgdev, objs, vram->vram_node.start -
		    vgdev->host_visible_region.addr);
		if (error) {
			/* it was not asked */
			virtio_gpu_array_put_free(objs);
			leave_window(vgdev, vram);
			return (error);
		}
		virtio_gpu_notify(vgdev);
	}
	if (wait_event_timeout(vgdev->resp_wq,
	    vram->map_state != STATE_INITIALIZING, 30 * HZ) == 0)
		return (-EBUSY);
	if (vram->map_state == STATE_OK && !vram->forgotten)
		return (0);
	/* refused: then it is not there */
	leave_window(vgdev, vram);
	return (-EIO);
}

/* The host has (or has not) taken it out of the window. */
void
virtio_gpu_vram_unmapped(struct virtio_gpu_device *vgdev,
    struct virtio_gpu_object *bo, bool ok)
{
	struct virtio_gpu_object_vram *vram = to_virtio_gpu_vram(bo);

	if (ok)
		leave_window(vgdev, vram);
	virtio_gpu_vram_free(bo);
}

/*
 * One request that names the object is over. After the last one it ends; if
 * its place in the window is not free then it waits, with its place, for a
 * reset of the device.
 */
void
virtio_gpu_vram_free(struct virtio_gpu_object *bo)
{
	struct virtio_gpu_object_vram *vram = to_virtio_gpu_vram(bo);
	struct drm_gem_object *obj = &bo->base.base;
	struct virtio_gpu_device *vgdev = obj->dev->dev_private;

	if (vram->ending > 0 && --vram->ending > 0)
		return;
	/* (one that was refused is not there) */
	if (vram->forgotten || vram->map_state == STATE_ERR)
		leave_window(vgdev, vram);
	if (drm_mm_node_allocated(&vram->vram_node)) {
		list_move_tail(&bo->all, &vgdev->zombies);
		return;
	}
	list_del(&bo->all);
	bo->acct->objects--;
	account_put(bo->acct);
	drm_gem_object_release(obj);
	kfree(vram);
}

/* The device was reset: nothing is in the window any more. */
void
virtio_gpu_vram_forget(struct virtio_gpu_device *vgdev,
    struct virtio_gpu_object *bo)
{
	struct virtio_gpu_object_vram *vram = to_virtio_gpu_vram(bo);

	/*
	 * A program may still have the place mapped: it stays the object's
	 * until that has gone.
	 */
	vram->forgotten = true;
}
