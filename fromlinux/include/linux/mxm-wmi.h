/* FreeTNU: old laptops' switch between two graphics chips */
#ifndef _FREETNU_LINUX_MXM_WMI_H
#define _FREETNU_LINUX_MXM_WMI_H
#include <linux/acpi.h>
static inline bool mxm_wmi_supported(void) { return false; }
static inline int mxm_wmi_call_mxds(int adapter) { return -ENODEV; }
static inline int mxm_wmi_call_mxmx(int adapter) { return -ENODEV; }
#endif
