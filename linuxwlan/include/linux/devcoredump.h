#ifndef _LX_LINUX_DEVCOREDUMP_H
#define _LX_LINUX_DEVCOREDUMP_H
#include <linux/vmalloc.h>
#define dev_coredumpv(d, p, n, g)	vfree(p)
#define dev_coredumpm(d, o, p, n, g, r, f) f(p)
#endif
