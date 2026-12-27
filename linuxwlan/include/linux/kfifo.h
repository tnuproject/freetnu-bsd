/*
 * A ring of things of one type, one end written and one read at a time.
 */
#ifndef _LINUX_KFIFO_H
#define _LINUX_KFIFO_H
#include <linux/slab.h>
#include <linux/log2.h>
#define DECLARE_KFIFO_PTR(name, type)	struct { type *ring; unsigned int in, out, size; } name
#define INIT_KFIFO(f)		do { (f).ring = NULL; (f).in = (f).out = (f).size = 0; } while (0)
#define kfifo_alloc(f, n, g)	({						\
	unsigned int n_ = roundup_pow_of_two((unsigned long)(n));		\
	(f)->in = (f)->out = 0;							\
	(f)->ring = kcalloc(n_, sizeof(*(f)->ring), g);				\
	(f)->size = (f)->ring != NULL ? n_ : 0;					\
	(f)->ring != NULL ? 0 : -ENOMEM; })
#define kfifo_free(f)		do { kfree((f)->ring); INIT_KFIFO(*(f)); } while (0)
#define kfifo_len(f)		((f)->in - (f)->out)
#define kfifo_is_empty(f)	((f)->in == (f)->out)
#define kfifo_is_full(f)	(kfifo_len(f) >= (f)->size)
#define kfifo_init(f, p, b)	((f)->ring = (void *)(p), (f)->in = (f)->out = 0, (f)->size = rounddown_pow_of_two((unsigned long)(b) / sizeof(*(f)->ring)), 0)
#define kfifo_put(f, v)		(kfifo_len(f) >= (f)->size ? 0 : ((f)->ring[(f)->in & ((f)->size - 1)] = (v), (f)->in++, 1))
#define kfifo_get(f, v)		(kfifo_is_empty(f) ? 0 : (*(v) = (f)->ring[(f)->out & ((f)->size - 1)], (f)->out++, 1))
#endif
