/*
 * FreeTNU: commands to the display engine of NV50 to GP100
 * Written from how nouveau uses it. BSD 2-Clause license, see LICENSE.
 */
#ifndef _FREETNU_NOUVEAU_INCLUDE_NVIF_PUSH507C_H
#define _FREETNU_NOUVEAU_INCLUDE_NVIF_PUSH507C_H
#include <nvif/push.h>
#include <nvhw/class/cl507c.h>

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

#undef PUSH_DISP_HDR
#define PUSH_DISP_HDR(op, mthd, count)					\
	(NVDEF(NV507C, DMA, OPCODE, op) | NVVAL(NV507C, DMA, METHOD_COUNT, (count)) | \
	    NVVAL(NV507C, DMA, METHOD_OFFSET, (mthd) >> 2))

/* the channel is the object: `s` says nothing */
#define PUSH_MTHD_HDR(p, s, m, c)	PUSH_DATA__((p), PUSH_DISP_HDR(METHOD, m, c), " methods")
#define PUSH_MTHD_INC			4:4
#define PUSH_NINC_HDR(p, s, m, c)	PUSH_DATA__((p), PUSH_DISP_HDR(NONINC_METHOD, m, c), " method")
#define PUSH_NINC_INC			0:0

#undef PUSH_JUMP
#define PUSH_JUMP(p, o)			PUSH_DATA__((p), NVDEF(NV507C, DMA, OPCODE, JUMP) | \
	    NVVAL(NV507C, DMA, JUMP_OFFSET, (o) >> 2), " jump")
#endif
