/*
 * MediaTek MT7663 on USB: commands to its processor, and its start. FreeTNU's
 * own, since Linux's file for this is under the GPL alone; the pattern is that
 * of mt7921/usb.c beside it.
 *
 * Copyright (c) 2026 The FreeTNU project
 *
 * Permission to use, copy, modify, and distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 *
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
 * WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
 * ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
 * WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
 * ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
 * OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 */
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/usb.h>

#include "../../mt76/mt7615/mt7615.h"
#include "../../mt76/mt7615/mac.h"
#include "../../mt76/mt7615/mcu.h"
#include "../../mt76/mt7615/regs.h"

static int
mt7663u_mcu_send(struct mt76_dev *mdev, struct sk_buff *skb, int cmd, int *seq)
{
	struct mt7615_dev *dev = container_of(mdev, struct mt7615_dev, mt76);
	u32 len;
	int ret;

	mt7615_mcu_fill_msg(dev, skb, cmd, seq);
	mdev->mcu.timeout = 3 * HZ;

	/* the length goes ahead; then up to a whole word, and an empty one */
	len = skb->len;
	put_unaligned_le32(len, skb_push(skb, sizeof(u32)));
	__skb_put_zero(skb, round_up(skb->len, 4) + 4 - skb->len);

	ret = mt76u_bulk_msg(mdev, skb->data, skb->len, NULL, 1000,
	    cmd == MCU_CMD(FW_SCATTER) ? MT_EP_OUT_AC_BE :
	    MT_EP_OUT_INBAND_CMD);
	dev_kfree_skb(skb);
	return ret;
}

int
mt7663u_mcu_power_on(struct mt7615_dev *dev)
{
	int ret = mt76u_vendor_request(&dev->mt76, MT_VEND_POWER_ON,
	    USB_DIR_OUT | USB_TYPE_VENDOR, 0, 1, NULL, 0);

	if (ret)
		return ret;
	if (!mt76_poll_msec(dev, MT_CONN_ON_MISC, MT_TOP_MISC2_FW_PWR_ON,
	    FW_STATE_PWR_ON << 1, 500)) {
		dev_err(dev->mt76.dev, "Timeout for power on\n");
		return -EIO;
	}
	return 0;
}

int
mt7663u_mcu_init(struct mt7615_dev *dev)
{
	static const struct mt76_mcu_ops ops = {
		.headroom = MT_USB_HDR_SIZE + sizeof(struct mt7615_mcu_txd),
		.tailroom = MT_USB_TAIL_SIZE,
		.mcu_skb_send_msg = mt7663u_mcu_send,
		.mcu_parse_response = mt7615_mcu_parse_response,
	};
	int ret;

	dev->mt76.mcu_ops = &ops;
	mt76_set(dev, MT_UDMA_TX_QSEL, MT_FW_DL_EN);

	/* it was running when it was plugged in: from the beginning */
	if (test_and_clear_bit(MT76_STATE_POWER_OFF, &dev->mphy.state)) {
		ret = mt7615_mcu_restart(&dev->mt76);
		if (ret)
			return ret;
		if (!mt76_poll_msec(dev, MT_CONN_ON_MISC,
		    MT_TOP_MISC2_FW_PWR_ON, 0, 500))
			return -EIO;
		ret = mt7663u_mcu_power_on(dev);
		if (ret)
			return ret;
	}

	ret = __mt7663_load_firmware(dev);
	if (ret)
		return ret;

	mt76_clear(dev, MT_UDMA_TX_QSEL, MT_FW_DL_EN);
	set_bit(MT76_STATE_MCU_RUNNING, &dev->mphy.state);
	return 0;
}
