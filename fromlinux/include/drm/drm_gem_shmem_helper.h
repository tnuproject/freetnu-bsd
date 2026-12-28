/*
 * FreeTNU: objects in ordinary memory for the virtio-gpu driver. Linux's
 * helper of this name takes them page by page from a file system in memory;
 * here an object has as few pieces as there are, for its whole life, because
 * the host takes a list of them. The code is freetnu/drm/virtio_gpu_mem.c.
 * BSD 2-Clause license, see LICENSE.
 */
#ifndef _DRM_GEM_SHMEM_HELPER_H
#define _DRM_GEM_SHMEM_HELPER_H

#include <drm/drm_gem.h>

struct iosys_map;

struct drm_gem_shmem_piece {
	paddr_t		pa;
	uint32_t	first;		/* of its pages, counted in the object */
	uint32_t	pages;
};

struct drm_gem_shmem_object {
	struct drm_gem_object		base;
	struct drm_gem_shmem_piece	*pieces;
	unsigned int			npieces, room;
};

extern const struct uvm_pagerops drm_pgops;
#define drm_gem_shmem_vm_ops	drm_pgops

struct drm_gem_shmem_object *drm_gem_shmem_create(struct drm_device *, size_t);
void	drm_gem_shmem_free(struct drm_gem_shmem_object *);
/* only an object of one piece has an address in the kernel */
int	drm_gem_shmem_object_vmap(struct drm_gem_object *, struct iosys_map *);
void	drm_gem_shmem_object_vunmap(struct drm_gem_object *, struct iosys_map *);
int	drm_gem_shmem_object_mmap(struct drm_gem_object *, vm_prot_t, voff_t,
	    vsize_t);

#endif
