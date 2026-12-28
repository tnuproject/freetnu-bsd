#ifndef _LX_LINUX_SLAB_H
#define _LX_LINUX_SLAB_H
#include_next <linux/slab.h>
#include <linux/string.h>

struct kmem_cache { size_t size; };
void	*lx_krealloc(const void *, size_t, gfp_t);
struct kmem_cache *lx_kmem_cache(size_t);
#define krealloc(p, n, g)	lx_krealloc(p, n, g)
#define kvmemdup(p, n, g)	kmemdup(p, n, g)
#define kfree_sensitive(p)	kfree(p)
#define kmem_cache_create(n, s, a, f, c) lx_kmem_cache(s)
#define kmem_cache_destroy(c)	kfree(c)
#define kmem_cache_alloc(c, g)	kmalloc((c)->size, g)
#define kmem_cache_zalloc(c, g)	kzalloc((c)->size, g)
#define kmem_cache_free(c, p)	((void)(c), kfree(p))
#define SLAB_HWCACHE_ALIGN	0
#endif
