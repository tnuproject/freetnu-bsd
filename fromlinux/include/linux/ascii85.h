/* FreeTNU's: four bytes as five characters. */
#ifndef _LINUX_ASCII85_H
#define _LINUX_ASCII85_H

#include <linux/types.h>

#define ASCII85_BUFSZ	6

static inline long
ascii85_encode_len(long len)
{
	return DIV_ROUND_UP(len, 4);
}

static inline const char *
ascii85_encode(u32 in, char *out)
{
	int i;

	if (in == 0)
		return "z";
	out[5] = '\0';
	for (i = 4; i >= 0; i--) {
		out[i] = '!' + in % 85;
		in /= 85;
	}
	return out;
}

#endif
