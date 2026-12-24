/*
 * FreeTNU: commands in the format of NV04 to NV40
 * Written from how nouveau uses it. BSD 2-Clause license, see LICENSE.
 */
#ifndef _FREETNU_NOUVEAU_INCLUDE_NVIF_PUSH006C_H
#define _FREETNU_NOUVEAU_INCLUDE_NVIF_PUSH006C_H
#include <nvif/push.h>


/* what a program of this format may push: methods that count up by 4, up once
 * and then stay, stay, and one with its value in the command (where the format
 * has them) */
#undef PUSH_MTHD_HDR
#undef PUSH_MTHD_INC
#undef PUSH_1INC_HDR
#undef PUSH_1INC_INC
#undef PUSH_NINC_HDR
#undef PUSH_NINC_INC
#undef PUSH_IMMD_HDR

/* An object is bound to a subchannel by its method 0; which one is the driver's
 * own choice, but programs are told of the software object on 1. */
#define PUSH006C_SUBC_NV06E	0
#define PUSH006C_SUBC_NV176E	0
#define PUSH006C_SUBC_NV039	0
#define PUSH006C_SUBC_NV_SW	1
#define PUSH006C_SUBC_NV05F	2
#define PUSH006C_SUBC_NV09F	2

#define PUSH006C_HDR(op, class, mthd, count)				\
	((op) << 29 | (u32)(count) << 18 | PUSH006C_SUBC_##class << 13 | (mthd))

#define PUSH_MTHD_HDR(p, s, m, c)	PUSH_DATA__((p), PUSH006C_HDR(0, s, m, c), " methods")
#define PUSH_MTHD_INC			4:4
#define PUSH_NINC_HDR(p, s, m, c)	PUSH_DATA__((p), PUSH006C_HDR(2, s, m, c), " method")
#define PUSH_NINC_INC			0:0
#endif
