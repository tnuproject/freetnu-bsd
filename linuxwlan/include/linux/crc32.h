#ifndef _LX_LINUX_CRC32_H
#define _LX_LINUX_CRC32_H
#include <linux/types.h>
u32 lx_crc32_le(u32, const void *, size_t);
#define crc32_le(c, p, n)	lx_crc32_le(c, p, n)
#endif
