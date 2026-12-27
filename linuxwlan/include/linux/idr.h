/* Numbers for pointers (core/idr.c): a table that grows. */
#ifndef _LINUX_IDR_H
#define _LINUX_IDR_H
#include <linux/types.h>
struct idr { void **slot; int size, used, next; };
#define DEFINE_IDR(n)		struct idr n = { NULL, 0, 0, 0 }
void	 idr_init(struct idr *);
void	 idr_destroy(struct idr *);
int	 idr_alloc(struct idr *, void *, int, int, gfp_t);	/* from start to before end (0: no end) */
int	 idr_alloc_cyclic(struct idr *, void *, int, int, gfp_t);
void	*idr_find(const struct idr *, unsigned long);
void	*idr_remove(struct idr *, unsigned long);
void	*idr_replace(struct idr *, void *, unsigned long);
int	 idr_for_each(const struct idr *, int (*)(int, void *, void *), void *);
void	*idr_get_next(struct idr *, int *);
#define idr_is_empty(i)		((i)->used == 0)
#define idr_preload(g)		do { } while (0)
#define idr_preload_end()	do { } while (0)
#define idr_for_each_entry(i, e, id) \
	for ((id) = 0; ((e) = idr_get_next(i, &(id))) != NULL; (id)++)
#endif
