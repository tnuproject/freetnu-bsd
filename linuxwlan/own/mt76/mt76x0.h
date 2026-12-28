/*
 * Copyright (c) 2026 FreeTNU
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
/*
 * MediaTek MT7610, MT7630 and MT7650: one antenna, 802.11n and (7610, 7650)
 * 802.11ac, on PCI Express and on USB.  The MAC, the rings and the messages to
 * the firmware are those of the MT7612, for which mt76 has the code
 * (../../mt76/mt76x02*); what is their own is here:
 *   x0_radio.c   the radio: channel, calibration, sending power
 *   x0_card.c    what the card's memory says, switching on, what the stack asks
 *   x0_usb.c     the ones on USB
 * PCI Express and the loading of the firmware are mt76's own (mt76x0/pci.c,
 * pci_mcu.c, usb_mcu.c), which include this file by its name and know the
 * functions below by theirs.
 */
#ifndef X0_H
#define X0_H
#include <linux/module.h>
#include <linux/bitfield.h>
#include <linux/delay.h>
#include "../../mt76/mt76x02.h"
#include "../../mt76/mt76x02_eeprom.h"
#include "../../mt76/mt76x02_phy.h"
#include "../../mt76/mt76x02_mcu.h"

#define MT7610E_FIRMWARE	"mediatek/mt7610e.bin"
#define MT7650E_FIRMWARE	"mediatek/mt7650e.bin"
#define MT7610U_FIRMWARE	"mediatek/mt7610u.bin"

#define x0_chip(dev)	mt76_chip(&(dev)->mt76)
#define x0_on_usb(dev)	mt76_is_usb(&(dev)->mt76)
/* the card measures what it sends (TSSI) and wants to be corrected by that */
#define x0_measures(dev) \
	((mt76x02_eeprom_get(dev, MT_EE_NIC_CONF_1) & MT_EE_NIC_CONF_1_TX_ALC_EN) != 0)

/* x0_radio.c */
void	x0_radio_init(struct mt76x02_dev *);
void	x0_radio_channel(struct mt76x02_dev *, struct cfg80211_chan_def *);
void	x0_radio_power(struct mt76x02_dev *);
int	x0_bbp_init(struct mt76x02_dev *);
void	x0_rate_power(struct mt76x02_dev *, struct ieee80211_channel *,
	    struct mt76x02_rate_power *);
s8	x0_channel_power(struct mt76x02_dev *, struct ieee80211_channel *);

/* x0_radio.c, x0_card.c: for mt76x0/pci.c too */
void	mt76x0_phy_calibrate(struct mt76x02_dev *, bool first);
void	mt76x0_chip_onoff(struct mt76x02_dev *, bool on, bool reset);
void	mt76x0_mac_stop(struct mt76x02_dev *);
int	mt76x0_init_hardware(struct mt76x02_dev *);
int	mt76x0_register_device(struct mt76x02_dev *);
int	mt76x0_set_channel(struct mt76_phy *);
int	mt76x0_config(struct ieee80211_hw *, int radio, u32 changed);
int	mt76x0_set_sar_specs(struct ieee80211_hw *, const struct cfg80211_sar_specs *);

/* mt76x0/pci_mcu.c, mt76x0/usb_mcu.c */
int	mt76x0e_mcu_init(struct mt76x02_dev *);
int	mt76x0u_mcu_init(struct mt76x02_dev *);

#endif
