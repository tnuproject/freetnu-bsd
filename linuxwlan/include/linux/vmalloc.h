#ifndef _LX_LINUX_VMALLOC_H
#define _LX_LINUX_VMALLOC_H
#include_next <linux/vmalloc.h>
#include <linux/slab.h>
#define vfree(p)	kfree(p)	/* (takes a pointer to const too) */
#endif
