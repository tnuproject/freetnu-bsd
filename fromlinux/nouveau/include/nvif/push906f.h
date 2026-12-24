/*
 * FreeTNU: commands in the format of GF100
 * Written from how nouveau uses it. BSD 2-Clause license, see LICENSE.
 */
#ifndef _FREETNU_NOUVEAU_INCLUDE_NVIF_PUSH906F_H
#define _FREETNU_NOUVEAU_INCLUDE_NVIF_PUSH906F_H
#include <nvif/push.h>
#include <nvhw/class/cl906f.h>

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

/* From GK104 on the subchannel says which engine is meant: 4 is copying. */
#define PUSH906F_SUBC_NV906F	0
#define PUSH906F_SUBC_NVC36F	0
#define PUSH906F_SUBC_NV9039	2
#define PUSH906F_SUBC_NV90B5	4
#define PUSH906F_SUBC_NVA0B5	4

#define PUSH906F_HDR(op, class, mthd, n)				\
	(NVDEF(NV906F, DMA, SEC_OP, op) | NVVAL(NV906F, DMA, METHOD_COUNT, (n)) | \
	    NVVAL(NV906F, DMA, METHOD_SUBCHANNEL, PUSH906F_SUBC_##class) | \
	    NVVAL(NV906F, DMA, METHOD_ADDRESS, (mthd) >> 2))

#define PUSH_MTHD_HDR(p, s, m, c)	PUSH_DATA__((p), PUSH906F_HDR(INC_METHOD, s, m, c), " methods")
#define PUSH_MTHD_INC			4:4
#define PUSH_1INC_HDR(p, s, m, c)	PUSH_DATA__((p), PUSH906F_HDR(ONE_INC, s, m, c), " method, data")
#define PUSH_1INC_INC			4:0
#define PUSH_NINC_HDR(p, s, m, c)	PUSH_DATA__((p), PUSH906F_HDR(NON_INC_METHOD, s, m, c), " method")
#define PUSH_NINC_INC			0:0
#define PUSH_IMMD_HDR(p, s, m, v)	PUSH_DATA__((p), PUSH906F_HDR(IMMD_DATA_METHOD, s, m, v), " value")
#endif
