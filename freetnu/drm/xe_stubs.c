/*
 * The parts of xe that are not here: files of /sys, the performance counters
 * of the observation interface, the state of the card after a hang as a
 * file, the interface to the management engine (its firmware updates), and
 * giving memory back under pressure.
 */
#include "xe_configfs.h"
#include "xe_device.h"
#include "xe_devcoredump.h"
#include "xe_device_sysfs.h"
#include "xe_eu_stall.h"
#include "xe_gt_freq.h"
#include "xe_gt_sysfs.h"
#include "xe_gt_throttle.h"
#include "xe_heci_gsc.h"
#include "xe_hw_engine_class_sysfs.h"
#include "xe_late_bind_fw.h"
#include "xe_mmio_gem.h"
#include "xe_module.h"
#include "xe_nvm.h"
#include "xe_oa.h"
#include "xe_observation.h"
#include "xe_pci.h"
#include "xe_shrinker.h"
#include "xe_survivability_mode.h"
#include "xe_tile_sysfs.h"
#include "xe_vram_freq.h"
#include <drm/intel/i915_drm.h>

/* ---- /sys ---- */

int xe_device_sysfs_init(struct xe_device *xe) { return 0; }
int xe_gt_sysfs_init(struct xe_gt *gt) { return 0; }
int xe_tile_sysfs_init(struct xe_tile *tile) { return 0; }
int xe_hw_engine_class_sysfs_init(struct xe_gt *gt) { return 0; }
int xe_gt_throttle_init(struct xe_gt *gt) { return 0; }
u32 xe_gt_throttle_get_limit_reasons(struct xe_gt *gt) { return 0; }
int xe_vram_freq_sysfs_init(struct xe_tile *tile) { return 0; }
int xe_gt_freq_init(struct xe_gt *gt) { return 0; }

bool
xe_hw_engine_timeout_in_range(u64 timeout, u64 min, u64 max)
{
	return timeout >= min && timeout <= max;
}

/* what configfs would say of a card: nothing special */
int xe_configfs_init(void) { return 0; }
void xe_configfs_exit(void) { }
void xe_configfs_check_device(struct pci_dev *pdev) { }
u64 xe_configfs_get_engines_allowed(struct pci_dev *pdev) { return U64_MAX; }
bool xe_configfs_get_psmi_enabled(struct pci_dev *pdev) { return false; }
u32 xe_configfs_get_ctx_restore_mid_bb(struct pci_dev *pdev, enum xe_engine_class class, const u32 **cs) { return 0; }
u32 xe_configfs_get_ctx_restore_post_bb(struct pci_dev *pdev, enum xe_engine_class class, const u32 **cs) { return 0; }

/* ---- performance counters ---- */

int xe_oa_init(struct xe_device *xe) { return 0; }
int xe_oa_register(struct xe_device *xe) { return 0; }
u16 xe_oa_unit_id(struct xe_hw_engine *hwe) { return U16_MAX; }
u32 xe_oa_timestamp_frequency(struct xe_gt *gt) { return gt->info.reference_clock; }
int xe_eu_stall_init(struct xe_gt *gt) { return 0; }
size_t xe_eu_stall_get_per_xecore_buf_size(void) { return 0; }
size_t xe_eu_stall_data_record_size(struct xe_device *xe) { return 0; }
size_t xe_eu_stall_get_sampling_rates(u32 *n, const u64 **rates) { *n = 0; *rates = NULL; return 0; }
int xe_observation_ioctl(struct drm_device *dev, void *data, struct drm_file *file) { return -ENODEV; }
int xe_observation_sysctl_register(void) { return 0; }
void xe_observation_sysctl_unregister(void) { }

/* ---- after a hang ---- */

void
xe_print_blob_ascii85(struct drm_printer *p, const char *prefix, char suffix, const void *blob,
    size_t offset, size_t size)
{
}

/* ---- the management engine and the firmware of the card itself ---- */

int xe_heci_gsc_init(struct xe_device *xe) { return 0; }
void xe_heci_gsc_irq_handler(struct xe_device *xe, u32 iir) { }
void xe_heci_csc_irq_handler(struct xe_device *xe, u32 iir) { }
int xe_nvm_init(struct xe_device *xe) { return 0; }
int xe_late_bind_init(struct xe_late_bind *late_bind) { return 0; }
int xe_late_bind_fw_load(struct xe_late_bind *late_bind) { return 0; }
void xe_late_bind_wait_for_worker_completion(struct xe_late_bind *late_bind) { }
int xe_survivability_mode_boot_enable(struct xe_device *xe) { return -ENODEV; }
bool xe_survivability_mode_is_boot_enabled(struct xe_device *xe) { return false; }
bool xe_survivability_mode_is_requested(struct xe_device *xe) { return false; }

void
xe_survivability_mode_runtime_enable(struct xe_device *xe)
{
	drm_err(&xe->drm, "the card's firmware is damaged and has to be written again (not from here)\n");
}

/* ---- memory ---- */

/* set by the firmware on cards older than those this driver takes */
struct resource intel_graphics_stolen_res = DEFINE_RES_MEM(0, 0);

int xe_shrinker_create(struct xe_device *xe) { return 0; }
void xe_shrinker_mod_pages(struct xe_shrinker *s, long shrinkable, long purgeable) { }

struct xe_mmio_gem *
xe_mmio_gem_create(struct xe_device *xe, struct drm_file *file, phys_addr_t pa, size_t size)
{
	return ERR_PTR(-EOPNOTSUPP);
}

u64 xe_mmio_gem_mmap_offset(struct xe_mmio_gem *gem) { return 0; }
void xe_mmio_gem_destroy(struct xe_mmio_gem *gem, struct drm_file *file) { }

/* the card is found by xe_entry.c */
int xe_register_pci_driver(void) { return 0; }
void xe_unregister_pci_driver(void) { }
