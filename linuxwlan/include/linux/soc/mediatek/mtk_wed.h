/* The offload engine of MediaTek's router processors: not here. */
#ifndef _LX_MTK_WED_H
#define _LX_MTK_WED_H
struct mtk_wed_device { struct { bool hif2; u32 token_start; } wlan; u32 version; };
#define WED_WO_STA_REC	0
#define mtk_wed_device_active(d)	false
#define mtk_wed_get_rx_capa(d)		false
#define mtk_wed_is_amsdu_supported(d)	false
#define mtk_wed_device_detach(d)	do { } while (0)
#define mtk_wed_device_start(d, m)	do { } while (0)
#define mtk_wed_device_stop(d)		do { } while (0)
#define mtk_wed_device_dma_reset(d)	do { } while (0)
#define mtk_wed_device_irq_get(d, m)	0
#define mtk_wed_device_irq_set_mask(d, m) do { } while (0)
#define mtk_wed_device_update_msg(d, i, m, l) (-ENODEV)
#define mtk_wed_device_ppe_check(d, s, r, e) do { } while (0)
#define mtk_wed_device_setup_tc(d, n, t, x) (-EOPNOTSUPP)
#endif
