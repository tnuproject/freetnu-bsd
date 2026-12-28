/* What mt76x0/{pci,usb}_mcu.c want to know of the MT7610's processor. ISC licence, see mt76x0.h. */
#ifndef X0_MCU_H
#define X0_MCU_H
#include "../../mt76/mt76x02_mcu.h"
#define MT_MCU_IVB_SIZE		0x40		/* interrupt vectors, at the head of the firmware */
#define MT_MCU_DLM_OFFSET	0x80000		/* its data memory */
#define X0_MCU_RADIO		0x80000000	/* registers of the radio, for the messages that write lists */
/* what the firmware calibrates, by number */
enum { X0_CAL_R = 1, X0_CAL_RX_DC = 2, X0_CAL_LC = 3, X0_CAL_VCO = 12, X0_CAL_ALL = 0xff };
static inline bool mt76x0_firmware_running(struct mt76x02_dev *dev) { return (mt76_rr(dev, MT_MCU_COM_REG0) == 1); }
#endif
