/*
 * FreeTNU: commands in the format of NV50
 * Written from how nouveau uses it. BSD 2-Clause license, see LICENSE.
 */
#ifndef _FREETNU_NOUVEAU_INCLUDE_NVIF_PUSH206E_H
#define _FREETNU_NOUVEAU_INCLUDE_NVIF_PUSH206E_H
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

#define PUSH206E_SUBC_NV826F	0
#define PUSH206E_SUBC_NV5039	0
#define PUSH206E_SUBC_NV74C1	4
#define PUSH206E_SUBC_NV85B5	4

#define PUSH206E_HDR(op, class, mthd, count)				\
	((op) << 29 | (u32)(count) << 18 | PUSH206E_SUBC_##class << 13 | (mthd))

#define PUSH_MTHD_HDR(p, s, m, c)	PUSH_DATA__((p), PUSH206E_HDR(0, s, m, c), " methods")
#define PUSH_MTHD_INC			4:4
#define PUSH_NINC_HDR(p, s, m, c)	PUSH_DATA__((p), PUSH206E_HDR(2, s, m, c), " method")
#define PUSH_NINC_INC			0:0

/* go on at an address: for good, or until a command says return */
#include <nvhw/class/cl206e.h>
#undef PUSH_JUMP
#define PUSH_JUMP(p, o)			PUSH_DATA__((p), 1u << 29 | (u32)(o), " jump")
#define PUSH_CALL(p, o)			PUSH_DATA__((p), NV206E_DMA_OPCODE2_CALL | (u32)(o), " call")
#endif
