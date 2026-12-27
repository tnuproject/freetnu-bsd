/* Sine and cosine of whole degrees (own/brcmsmac/small.c); the name is Linux's. */
#ifndef _LINUX_CORDIC_H
#define _LINUX_CORDIC_H
#include <linux/types.h>
struct cordic_iq { s32 i, q; };		/* cosine and sine, 1.0 is 65536 */
/* to the nearest whole number */
#define CORDIC_FLOAT(x)		((x) >= 0 ? ((x) + 0x8000) >> 16 : -((0x8000 - (x)) >> 16))
struct cordic_iq cordic_calc_iq(s32 degrees);
#endif
