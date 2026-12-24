/* FreeTNU: the CRC of Ethernet and zip, a byte at a time. BSD 2-Clause license, see LICENSE. */
#ifndef _FREETNU_LINUX_CRC32_H
#define _FREETNU_LINUX_CRC32_H
#include <linux/types.h>

static inline u32
crc32_le(u32 crc, const void *data, size_t len)
{
	const u8 *p = data;
	int bit;

	while (len-- > 0)
		for (crc ^= *p++, bit = 0; bit < 8; bit++)
			crc = crc >> 1 ^ (crc & 1 ? 0xedb88320 : 0);
	return crc;
}
#endif
