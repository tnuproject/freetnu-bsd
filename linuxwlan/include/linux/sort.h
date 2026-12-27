#ifndef _LINUX_SORT_H
#define _LINUX_SORT_H
#include <linux/types.h>
void	lx_sort(void *, size_t, size_t, int (*)(const void *, const void *), void (*)(void *, void *, int));
#define sort(b, n, s, c, w)	lx_sort(b, n, s, c, w)
#endif
