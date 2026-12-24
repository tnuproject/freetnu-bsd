/*
 * FreeTNU: messages to and from the firmware of the security processor (SEC2)
 * Written from how nouveau uses it. BSD 2-Clause license, see LICENSE.
 */
#ifndef _FREETNU_NOUVEAU_INCLUDE_NVFW_SEC2_H
#define _FREETNU_NOUVEAU_INCLUDE_NVFW_SEC2_H
#include <core/falcon.h>

#define NV_SEC2_UNIT_INIT			0x01
#define NV_SEC2_UNIT_UNLOAD			0x06
#define NV_SEC2_UNIT_ACR			0x08
/* since Turing */
#define NV_SEC2_UNIT_V2_UNLOAD			0x05
#define NV_SEC2_UNIT_V2_ACR			0x07

/* Its first message says where the queues are. What comes after them is not
 * needed, and nvkm_falcon_msgq_recv_initmsg() skips it. */
struct nv_sec2_init_msg {
	struct nvfw_falcon_msg hdr;
#define NV_SEC2_INIT_MSG_INIT			0x00
	u8 msg_type;

	u8 num_queues;
	u16 os_debug_entry_point;
	struct {
		u32 offset;
		u16 size;
		u8 index;
#define NV_SEC2_INIT_MSG_QUEUE_ID_CMDQ		0x00
#define NV_SEC2_INIT_MSG_QUEUE_ID_MSGQ		0x01
		u8 id;
	} queue_info[2];
};

struct nv_sec2_acr_cmd {
	struct nvfw_falcon_cmd hdr;
#define NV_SEC2_ACR_CMD_BOOTSTRAP_FALCON	0x00
	u8 cmd_type;
};

struct nv_sec2_acr_msg {
	struct nvfw_falcon_msg hdr;
	u8 msg_type;
};

struct nv_sec2_acr_bootstrap_falcon_cmd {
	struct nv_sec2_acr_cmd cmd;
#define NV_SEC2_ACR_BOOTSTRAP_FALCON_FLAGS_RESET_YES	0x00000000
#define NV_SEC2_ACR_BOOTSTRAP_FALCON_FLAGS_RESET_NO	0x00000001
	u32 flags;
	u32 falcon_id;
};

struct nv_sec2_acr_bootstrap_falcon_msg {
	struct nv_sec2_acr_msg msg;
	u32 error_code;
	u32 falcon_id;
};
#endif
