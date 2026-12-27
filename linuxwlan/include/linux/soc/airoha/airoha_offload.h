/* MediaTek's cards behind a processor of Airoha's (routers): not here. */
#ifndef _LX_AIROHA_OFFLOAD_H
#define _LX_AIROHA_OFFLOAD_H
struct airoha_npu;
struct airoha_ppe_dev;
struct airoha_npu_tx_dma_desc { u32 x; };
struct airoha_npu_rx_dma_desc { u32 x; };
enum airoha_npu_wlan_set_cmd { AIROHA_NPU_SET_NONE };
enum airoha_npu_wlan_get_cmd { AIROHA_NPU_GET_NONE };
#define airoha_npu_wlan_send_msg(n, i, c, v, l, g)	(-EOPNOTSUPP)
#define airoha_npu_wlan_get_msg(n, i, c, v, l, g)	(-EOPNOTSUPP)
#endif
