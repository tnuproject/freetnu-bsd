#ifndef _LINUX_HW_RANDOM_H
#define _LINUX_HW_RANDOM_H
#include <linux/types.h>
struct hwrng { const char *name; int (*read)(struct hwrng *, void *, size_t, bool); unsigned long priv; unsigned short quality; };
#endif
