/*
 * What Intel's driver says. Errors, warnings and a few facts go to the
 * kernel's log; what is for developers only with the boot option
 * iwldebug=MASK (the bits below; iwldebug=0x7fffffff: all of it).
 */
#ifndef _IWL_DEBUG_H
#define _IWL_DEBUG_H
#include <linux/device.h>

#define IWL_DL_ASSOC		0x00000001
#define IWL_DL_EEPROM		0x00000002
#define IWL_DL_FW		0x00000004
#define IWL_DL_RADIO		0x00000008
#define IWL_DL_HC		0x00000010
#define IWL_DL_HT		0x00000020
#define IWL_DL_INFO		0x00000040
#define IWL_DL_ISR		0x00000080
#define IWL_DL_LAR		0x00000100
#define IWL_DL_MAC80211		0x00000200
#define IWL_DL_POWER		0x00000400
#define IWL_DL_RATE		0x00000800
#define IWL_DL_RF_KILL		0x00001000
#define IWL_DL_RX		0x00002000
#define IWL_DL_SCAN		0x00004000
#define IWL_DL_STATS		0x00008000
#define IWL_DL_TE		0x00010000
#define IWL_DL_TEMP		0x00020000
#define IWL_DL_TPT		0x00040000
#define IWL_DL_TX		0x00080000
#define IWL_DL_TX_QUEUES	0x00100000
#define IWL_DL_TX_REPLY		0x00200000
#define IWL_DL_DROP		0x00400000
#define IWL_DL_EHT		0x00800000

#define iwl_have_debug_level(l)	((iwlwifi_mod_params.debug_level & (l)) != 0)
void	iwl_print_hex_dump(const void *, u32, const void *, size_t);

#define IWL_ERR_DEV(d, ...)	dev_err(d, __VA_ARGS__)
#define IWL_ERR(m, ...)		dev_err((m)->dev, __VA_ARGS__)
#define IWL_ERR_LIMIT(m, ...)	dev_err_ratelimited((m)->dev, __VA_ARGS__)
#define IWL_CRIT(m, ...)	dev_crit((m)->dev, __VA_ARGS__)
#define IWL_WARN(m, ...)	dev_warn((m)->dev, __VA_ARGS__)
#define IWL_INFO(m, ...)	dev_info((m)->dev, __VA_ARGS__)
/* (level 5 is always said: the option has asked for it) */
#define IWL_DEBUG_DEV(d, l, ...) do { if (iwl_have_debug_level(l)) lx_dev_printk(5, d, __VA_ARGS__); } while (0)
#define IWL_DEBUG(m, l, ...)	IWL_DEBUG_DEV((m)->dev, IWL_DL_##l, __VA_ARGS__)

#define IWL_DEBUG_DEV_POWER(d, ...) IWL_DEBUG_DEV(d, IWL_DL_POWER, __VA_ARGS__)
#define IWL_DEBUG_DROP(m, ...)	IWL_DEBUG(m, DROP, __VA_ARGS__)
#define IWL_DEBUG_EEPROM(d, ...) IWL_DEBUG_DEV(d, IWL_DL_EEPROM, __VA_ARGS__)
#define IWL_DEBUG_EHT(m, ...)	IWL_DEBUG(m, EHT, __VA_ARGS__)
#define IWL_DEBUG_FW(m, ...)	IWL_DEBUG(m, FW, __VA_ARGS__)
#define IWL_DEBUG_FW_INFO(m, ...) IWL_DEBUG(m, FW, __VA_ARGS__)
#define IWL_DEBUG_HC(m, ...)	IWL_DEBUG(m, HC, __VA_ARGS__)
#define IWL_DEBUG_HT(m, ...)	IWL_DEBUG(m, HT, __VA_ARGS__)
#define IWL_DEBUG_INFO(m, ...)	IWL_DEBUG(m, INFO, __VA_ARGS__)
#define IWL_DEBUG_ISR(m, ...)	IWL_DEBUG(m, ISR, __VA_ARGS__)
#define IWL_DEBUG_LAR(m, ...)	IWL_DEBUG(m, LAR, __VA_ARGS__)
#define IWL_DEBUG_MAC80211(m, ...) IWL_DEBUG(m, MAC80211, __VA_ARGS__)
#define IWL_DEBUG_POWER(m, ...)	IWL_DEBUG(m, POWER, __VA_ARGS__)
#define IWL_DEBUG_RADIO(m, ...)	IWL_DEBUG(m, RADIO, __VA_ARGS__)
#define IWL_DEBUG_RATE(m, ...)	IWL_DEBUG(m, RATE, __VA_ARGS__)
#define IWL_DEBUG_RF_KILL(m, ...) IWL_DEBUG(m, RF_KILL, __VA_ARGS__)
#define IWL_DEBUG_RX(m, ...)	IWL_DEBUG(m, RX, __VA_ARGS__)
#define IWL_DEBUG_SCAN(m, ...)	IWL_DEBUG(m, SCAN, __VA_ARGS__)
#define IWL_DEBUG_STATS(m, ...)	IWL_DEBUG(m, STATS, __VA_ARGS__)
#define IWL_DEBUG_TE(m, ...)	IWL_DEBUG(m, TE, __VA_ARGS__)
#define IWL_DEBUG_TEMP(m, ...)	IWL_DEBUG(m, TEMP, __VA_ARGS__)
#define IWL_DEBUG_TPT(m, ...)	IWL_DEBUG(m, TPT, __VA_ARGS__)
#define IWL_DEBUG_TX(m, ...)	IWL_DEBUG(m, TX, __VA_ARGS__)
#define IWL_DEBUG_TX_QUEUES(m, ...) IWL_DEBUG(m, TX_QUEUES, __VA_ARGS__)
#define IWL_DEBUG_TX_REPLY(m, ...) IWL_DEBUG(m, TX_REPLY, __VA_ARGS__)
#endif
