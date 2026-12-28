/*
 * MediaTek's MT7610U, MT7630U and MT7650U: the small adapters of 433 Mbit/s.
 * ISC licence, see mt76x0.h; the order of things on USB is that of
 * mt76x2/usb.c.
 */
#include "mt76x0.h"
#include "mcu.h"
#include "../../mt76/mt76x02_usb.h"

static const struct usb_device_id x0_usb_cards[] = {
	{ USB_DEVICE(0x148f, 0x7610) }, { USB_DEVICE(0x148f, 0x761a) }, { USB_DEVICE(0x148f, 0x760a) },
	{ USB_DEVICE(0x0e8d, 0x7610) }, { USB_DEVICE(0x13b1, 0x003e) },	/* MediaTek, Linksys AE6000 */
	{ USB_DEVICE(0x7392, 0xa711) }, { USB_DEVICE(0x7392, 0xb711) },	/* Edimax */
	{ USB_DEVICE(0x7392, 0xc711) },					/* Devolo */
	{ USB_DEVICE(0x0b05, 0x17d1) }, { USB_DEVICE(0x0b05, 0x17db) },	/* Asus USB-AC51, AC50 */
	{ USB_DEVICE(0x0df6, 0x0075) }, { USB_DEVICE(0x0df6, 0x0079) },	/* Sitecom */
	{ USB_DEVICE(0x2019, 0xab31) }, { USB_DEVICE(0x2001, 0x3d02) },	/* Planex GW-450D, D-Link DWA-171 B1 */
	{ USB_DEVICE(0x0586, 0x3425) }, { USB_DEVICE(0x07b8, 0x7610) },	/* Zyxel NWD6505, AboCom */
	{ USB_DEVICE(0x04bb, 0x0951) }, { USB_DEVICE(0x057c, 0x8502) },	/* I-O Data, AVM AC 430 */
	{ USB_DEVICE(0x293c, 0x5702) }, { USB_DEVICE(0x20f4, 0x806b) },	/* Comcast, TRENDnet TEW-806UBH */
	{ USB_DEVICE(0x2357, 0x0123) }, { USB_DEVICE(0x2357, 0x010b) },	/* TP-Link T2UHP */
	{ USB_DEVICE(0x2357, 0x0105), .driver_info = 1 },		/* TP-Link T1U: 5 GHz only, whatever it says */
	/* the ones with Bluetooth: only their Wi-Fi side */
	{ USB_DEVICE_AND_INTERFACE_INFO(0x0e8d, 0x7630, 0xff, 0x02, 0xff) },
	{ USB_DEVICE_AND_INTERFACE_INFO(0x0e8d, 0x7650, 0xff, 0x02, 0xff) },
	{ }
};

static int
x0_usb_up(struct mt76x02_dev *dev, bool reset)
{
	int error;
	u32 v;

	mt76x0_chip_onoff(dev, true, reset);
	if (!mt76x02_wait_for_mac(&dev->mt76))
		return (-ETIMEDOUT);
	error = mt76x0u_mcu_init(dev);
	if (error < 0)
		return (error);

	/* a transfer for each frame that comes, not several in one */
	v = mt76_rr(dev, MT_USB_DMA_CFG);
	v |= MT_USB_DMA_CFG_RX_BULK_EN | MT_USB_DMA_CFG_TX_BULK_EN;
	v &= ~MT_USB_DMA_CFG_RX_BULK_AGG_EN;
	mt76_wr(dev, MT_USB_DMA_CFG, v);
	/* what is left of before is thrown away */
	mt76_wr(dev, MT_USB_DMA_CFG, v | MT_USB_DMA_CFG_RX_DROP_OR_PAD);
	mt76_wr(dev, MT_USB_DMA_CFG, v & ~MT_USB_DMA_CFG_RX_DROP_OR_PAD);

	error = mt76x0_init_hardware(dev);
	if (error)
		return (error);
	mt76x02u_init_beacon_config(dev);
	mt76_rmw(dev, MT_US_CYC_CFG, MT_US_CYC_CNT, 0x1e);
	mt76_wr(dev, MT_TXOP_CTRL_CFG, FIELD_PREP(MT_TXOP_TRUN_EN, 0x3f) | FIELD_PREP(MT_TXOP_EXT_CCA_DLY, 0x58));
	return (0);
}

static void
x0_usb_down(struct mt76x02_dev *dev)
{
	clear_bit(MT76_STATE_INITIALIZED, &dev->mphy.state);
	mt76x0_chip_onoff(dev, false, false);
	mt76u_queues_deinit(&dev->mt76);
}

static int
x0_usb_start(struct ieee80211_hw *hw)
{
	struct mt76x02_dev *dev = hw->priv;
	int error;

	error = mt76x02u_mac_start(dev);
	if (error)
		return (error);
	mt76x0_phy_calibrate(dev, true);
	ieee80211_queue_delayed_work(hw, &dev->mphy.mac_work, MT_MAC_WORK_INTERVAL);
	ieee80211_queue_delayed_work(hw, &dev->cal_work, MT_CALIBRATE_INTERVAL);
	set_bit(MT76_STATE_RUNNING, &dev->mphy.state);
	return (0);
}

static void
x0_usb_stop(struct ieee80211_hw *hw, bool suspend)
{
	struct mt76x02_dev *dev = hw->priv;

	clear_bit(MT76_STATE_RUNNING, &dev->mphy.state);
	cancel_delayed_work_sync(&dev->cal_work);
	cancel_delayed_work_sync(&dev->mphy.mac_work);
	mt76u_stop_tx(&dev->mt76);
	mt76x02u_exit_beacon_config(dev);
	if (test_bit(MT76_REMOVED, &dev->mphy.state))
		return;		/* pulled out */
	if (!mt76_poll(dev, MT_USB_DMA_CFG, MT_USB_DMA_CFG_TX_BUSY, 0, 1000))
		dev_warn(dev->mt76.dev, "what is to be sent does not end\n");
	mt76x0_mac_stop(dev);
	if (!mt76_poll(dev, MT_USB_DMA_CFG, MT_USB_DMA_CFG_RX_BUSY, 0, 1000))
		dev_warn(dev->mt76.dev, "what comes does not end\n");
}

static const struct ieee80211_ops x0_usb_ops = {
	.add_chanctx = ieee80211_emulate_add_chanctx,
	.remove_chanctx = ieee80211_emulate_remove_chanctx,
	.change_chanctx = ieee80211_emulate_change_chanctx,
	.switch_vif_chanctx = ieee80211_emulate_switch_vif_chanctx,
	.start = x0_usb_start,
	.stop = x0_usb_stop,
	.config = mt76x0_config,
	.set_sar_specs = mt76x0_set_sar_specs,
	.tx = mt76x02_tx,
	.wake_tx_queue = mt76_wake_tx_queue,
	.add_interface = mt76x02_add_interface,
	.remove_interface = mt76x02_remove_interface,
	.configure_filter = mt76x02_configure_filter,
	.bss_info_changed = mt76x02_bss_info_changed,
	.sta_state = mt76_sta_state,
	.sta_pre_rcu_remove = mt76_sta_pre_rcu_remove,
	.sta_rate_tbl_update = mt76x02_sta_rate_tbl_update,
	.ampdu_action = mt76x02_ampdu_action,
	.set_key = mt76x02_set_key,
	.conf_tx = mt76x02_conf_tx,
	.set_rts_threshold = mt76x02_set_rts_threshold,
	.sw_scan_start = mt76_sw_scan,
	.sw_scan_complete = mt76x02_sw_scan_complete,
	.get_txpower = mt76_get_txpower,
	.get_survey = mt76_get_survey,
	.get_antenna = mt76_get_antenna,
	.set_tim = mt76_set_tim,
	.release_buffered_frames = mt76_release_buffered_frames,
};

static int
x0_usb_register(struct mt76x02_dev *dev)
{
	struct mt76_usb *usb = &dev->mt76.usb;
	int error;

	usb->mcu.data = devm_kmalloc(dev->mt76.dev, MCU_RESP_URB_SIZE, GFP_KERNEL);
	if (usb->mcu.data == NULL)
		return (-ENOMEM);
	error = mt76u_alloc_queues(&dev->mt76);
	if (error == 0)
		error = x0_usb_up(dev, true);
	if (error == 0) {
		dev->mt76.hw->max_tx_fragments = usb->sg_en ? MT_TX_SG_MAX_SIZE : 1;
		error = mt76x0_register_device(dev);
	}
	if (error) {
		x0_usb_down(dev);
		return (error);
	}
	set_bit(MT76_STATE_INITIALIZED, &dev->mphy.state);
	return (0);
}

static int
x0_usb_probe(struct usb_interface *intf, const struct usb_device_id *id)
{
	static const struct mt76_driver_ops ops = {
		.drv_flags = MT_DRV_SW_RX_AIRTIME | MT_DRV_IGNORE_TXS_FAILED,
		.survey_flags = SURVEY_INFO_TIME_TX,
		.update_survey = mt76x02_update_channel,
		.set_channel = mt76x0_set_channel,
		.tx_prepare_skb = mt76x02u_tx_prepare_skb,
		.tx_complete_skb = mt76x02u_tx_complete_skb,
		.tx_status_data = mt76x02_tx_status_data,
		.rx_skb = mt76x02_queue_rx_skb,
		.sta_ps = mt76x02_sta_ps,
		.sta_add = mt76x02_sta_add,
		.sta_remove = mt76x02_sta_remove,
	};
	struct mt76x02_dev *dev;
	struct mt76_dev *mdev;
	int error;

	mdev = mt76_alloc_device(&intf->dev, sizeof(*dev), &x0_usb_ops, &ops);
	if (mdev == NULL)
		return (-ENOMEM);
	dev = container_of(mdev, struct mt76x02_dev, mt76);
	mutex_init(&dev->phy_mutex);
	dev->no_2ghz = id->driver_info != 0;

	usb_reset_device(interface_to_usbdev(intf));
	usb_set_intfdata(intf, dev);
	mt76x02u_init_mcu(mdev);
	error = mt76u_init(mdev, intf);
	if (error)
		goto out;

	/* off first: after a restart the firmware of before still runs and takes no other */
	mt76x0_chip_onoff(dev, false, false);
	if (!mt76x02_wait_for_mac(mdev)) {
		error = -ETIMEDOUT;
		goto out;
	}
	mdev->rev = mt76_rr(dev, MT_ASIC_VERSION);
	dev_info(mdev->dev, "MT%04x, revision %04x\n", mt76_chip(mdev), mt76_rev(mdev));
	error = is_mt76x0(dev) ? x0_usb_register(dev) : -ENODEV;
	if (error == 0)
		return (0);
out:
	usb_set_intfdata(intf, NULL);
	mt76u_queues_deinit(mdev);
	mt76_free_device(mdev);
	return (error);
}

static void
x0_usb_disconnect(struct usb_interface *intf)
{
	struct mt76x02_dev *dev = usb_get_intfdata(intf);

	if (dev == NULL || !test_bit(MT76_STATE_INITIALIZED, &dev->mphy.state))
		return;
	set_bit(MT76_REMOVED, &dev->mphy.state);
	ieee80211_unregister_hw(dev->mt76.hw);
	x0_usb_down(dev);
	usb_set_intfdata(intf, NULL);
	mt76_free_device(&dev->mt76);
}

#ifdef CONFIG_PM
static int
x0_usb_suspend(struct usb_interface *intf, pm_message_t how)
{
	struct mt76x02_dev *dev = usb_get_intfdata(intf);

	mt76u_stop_rx(&dev->mt76);
	clear_bit(MT76_STATE_MCU_RUNNING, &dev->mphy.state);
	mt76x0_chip_onoff(dev, false, false);
	return (0);
}

static int
x0_usb_resume(struct usb_interface *intf)
{
	struct mt76x02_dev *dev = usb_get_intfdata(intf);
	int error;

	error = mt76u_resume_rx(&dev->mt76);
	if (error >= 0)
		error = x0_usb_up(dev, false);
	if (error < 0)
		x0_usb_down(dev);
	return (error);
}
#endif

MODULE_DEVICE_TABLE(usb, x0_usb_cards);
MODULE_FIRMWARE(MT7610E_FIRMWARE);
MODULE_FIRMWARE(MT7610U_FIRMWARE);

static struct usb_driver x0_usb_driver = {
	.name		= "mt76x0u",
	.id_table	= x0_usb_cards,
	.probe		= x0_usb_probe,
	.disconnect	= x0_usb_disconnect,
#ifdef CONFIG_PM
	.suspend	= x0_usb_suspend,
	.resume		= x0_usb_resume,
	.reset_resume	= x0_usb_resume,
#endif
	.soft_unbind	= 1,
	.disable_hub_initiated_lpm = 1,
};
module_usb_driver(x0_usb_driver);

MODULE_DESCRIPTION("MediaTek MT7610U, MT7630U and MT7650U wireless");
MODULE_LICENSE("Dual BSD/GPL");
