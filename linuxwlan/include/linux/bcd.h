#ifndef _LX_LINUX_BCD_H
#define _LX_LINUX_BCD_H
#define bcd2bin(x)	(((x) & 15) + ((x) >> 4) * 10)
#define bin2bcd(x)	((((x) / 10) << 4) + (x) % 10)
#endif
