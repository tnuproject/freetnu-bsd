/* SPDX-License-Identifier: GPL-2.0 OR BSD-3-Clause */
/*
 * What Intel's driver has beyond a station that joins networks, and is not
 * brought in: copies of the firmware's memory for its developers (fw/dbg.c),
 * waking the machine by the network (mld/d3.c), measuring distances
 * (mld/ftm-initiator.c), neighbours without an access point (mld/nan.c), the
 * card's clock (mld/ptp.c). The rest calls these names.
 *
 * iwl_fw_disable_dbg_asserts() is from fw/dbg.c:
 * Copyright (C) 2005-2014, 2018-2025 Intel Corporation
 */
#include <freetnu.h>
#include <linux/module.h>
#include "mld/mld.h"
#include "mld/nan.h"
#include "mld/d3.h"
#include "mld/ftm-initiator.h"
#include "mld/ptp.h"
#include "fw/dbg.h"
#include "fw/api/debug.h"

void
iwl_print_hex_dump(const void *drv, u32 level, const void *p, size_t n)
{
	if (iwl_have_debug_level(level))
		printk("iwlwifi: %*ph\n", (int)min(n, 64), p);
}

/* ---- fw/dbg.c: what the firmware's registers say is printed (fw/dump.c); no more is kept ---- */

const struct iwl_fw_dump_desc iwl_dump_desc_assert;

int
iwl_fw_dbg_collect_desc(struct iwl_fw_runtime *f, const struct iwl_fw_dump_desc *d, bool monitor_only, unsigned int delay)
{
	if (d != &iwl_dump_desc_assert)
		kfree(d);
	return (0);
}

int iwl_fw_dbg_error_collect(struct iwl_fw_runtime *f, enum iwl_fw_dbg_trigger t) { return (0); }
int iwl_fw_dbg_ini_collect(struct iwl_fw_runtime *f, struct iwl_fwrt_dump_data *d, bool sync) { return (0); }
int iwl_fw_dbg_collect(struct iwl_fw_runtime *f, enum iwl_fw_dbg_trigger t, const char *s, size_t n, struct iwl_fw_dbg_trigger_tlv *g) { return (0); }
int iwl_fw_dbg_collect_trig(struct iwl_fw_runtime *f, struct iwl_fw_dbg_trigger_tlv *g, const char *s, ...) { return (0); }
int iwl_fw_start_dbg_conf(struct iwl_fw_runtime *f, u8 id) { return (0); }
void iwl_fw_dbg_stop_restart_recording(struct iwl_fw_runtime *f, struct iwl_fw_dbg_params *p, bool stop) { }
void iwl_fw_dbg_clear_monitor_buf(struct iwl_fw_runtime *f) { }
void iwl_fw_dbg_read_d3_debug_data(struct iwl_fw_runtime *f) { }
void iwl_fw_error_dump_wk(struct work_struct *w) { }
void iwl_fw_dbg_stop_sync(struct iwl_fw_runtime *f) { iwl_dbg_tlv_del_timers(f->trans); }

void
iwl_fw_disable_dbg_asserts(struct iwl_fw_runtime *fwrt)
{
	struct iwl_fw_dbg_config_cmd cmd = {
		.type = cpu_to_le32(DEBUG_TOKEN_CONFIG_TYPE),
		.conf = cpu_to_le32(IWL_FW_DBG_CONFIG_TOKEN),
	};
	struct iwl_host_cmd hcmd = {
		.id = WIDE_ID(LONG_GROUP, LDBG_CONFIG_CMD),
		.data[0] = &cmd,
		.len[0] = sizeof(cmd),
	};

	iwl_trans_send_cmd(fwrt->trans, &hcmd);
}

/* ---- mld/d3.c: before the machine sleeps the interface is stopped (core/main.c) ---- */

int iwl_mld_no_wowlan_suspend(struct iwl_mld *m) { return (0); }
int iwl_mld_no_wowlan_resume(struct iwl_mld *m) { return (0); }
int iwl_mld_wowlan_suspend(struct iwl_mld *m, struct cfg80211_wowlan *w) { return (-EOPNOTSUPP); }
int iwl_mld_wowlan_resume(struct iwl_mld *m) { return (0); }
void iwl_mld_set_rekey_data(struct ieee80211_hw *hw, struct ieee80211_vif *v, struct cfg80211_gtk_rekey_data *d) { }

/* ---- mld/ftm-initiator.c, mld/nan.c, mld/ptp.c ---- */

int iwl_mld_ftm_start(struct iwl_mld *m, struct ieee80211_vif *v, struct cfg80211_pmsr_request *r) { return (-EOPNOTSUPP); }
void iwl_mld_handle_ftm_resp_notif(struct iwl_mld *m, struct iwl_rx_packet *p) { }
void iwl_mld_ftm_restart_cleanup(struct iwl_mld *m) { }

bool iwl_mld_nan_supported(struct iwl_mld *m) { return (false); }
int iwl_mld_start_nan(struct ieee80211_hw *hw, struct ieee80211_vif *v, struct cfg80211_nan_conf *c) { return (-EOPNOTSUPP); }
int iwl_mld_nan_change_config(struct ieee80211_hw *hw, struct ieee80211_vif *v, struct cfg80211_nan_conf *c, u32 what) { return (-EOPNOTSUPP); }
int iwl_mld_stop_nan(struct ieee80211_hw *hw, struct ieee80211_vif *v) { return (0); }
void iwl_mld_handle_nan_cluster_notif(struct iwl_mld *m, struct iwl_rx_packet *p) { }
void iwl_mld_handle_nan_dw_end_notif(struct iwl_mld *m, struct iwl_rx_packet *p) { }
bool iwl_mld_cancel_nan_cluster_notif(struct iwl_mld *m, struct iwl_rx_packet *p, u32 id) { return (true); }
bool iwl_mld_cancel_nan_dw_end_notif(struct iwl_mld *m, struct iwl_rx_packet *p, u32 id) { return (true); }

void iwl_mld_ptp_init(struct iwl_mld *m) { }
void iwl_mld_ptp_remove(struct iwl_mld *m) { }
u64 iwl_mld_ptp_get_adj_time(struct iwl_mld *m, u64 t) { return (t); }

/* ---- the boot option iwldebug=MASK ---- */

static int
iwl_options(void)
{
	iwlwifi_mod_params.debug_level = freetnu_option_num("iwldebug");
	return (0);
}
module_init(iwl_options);
