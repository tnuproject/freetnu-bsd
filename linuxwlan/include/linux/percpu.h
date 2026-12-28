/* All of a driver runs on one processor at a time (NR_CPUS in lx.h). */
#ifndef _LX_LINUX_PERCPU_H
#define _LX_LINUX_PERCPU_H
#include <linux/slab.h>
#define __percpu
#define alloc_percpu(t)		((t *)kzalloc(sizeof(t), GFP_KERNEL))
#define free_percpu(p)		kfree(p)
#define per_cpu_ptr(p, i)	(p)
#define this_cpu_ptr(p)		(p)
#endif
