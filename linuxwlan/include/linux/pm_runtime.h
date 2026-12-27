#ifndef _LINUX_PM_RUNTIME_H
#define _LINUX_PM_RUNTIME_H
#include <linux/pm.h>
/* The device stays on while its driver runs. */
#define pm_runtime_get_sync(d)		0
#define pm_runtime_get_noresume(d)	do { } while (0)
#define pm_runtime_put(d)		0
#define pm_runtime_put_sync(d)		0
#define pm_runtime_put_autosuspend(d)	0
#define pm_runtime_put_noidle(d)	do { } while (0)
#define pm_runtime_allow(d)		do { } while (0)
#define pm_runtime_forbid(d)		do { } while (0)
#define pm_runtime_enable(d)		do { } while (0)
#define pm_runtime_disable(d)		do { } while (0)
#define pm_runtime_mark_last_busy(d)	do { } while (0)
#define pm_runtime_set_autosuspend_delay(d, n) do { } while (0)
#define pm_runtime_use_autosuspend(d)	do { } while (0)
#define pm_runtime_dont_use_autosuspend(d) do { } while (0)
#define pm_runtime_set_active(d)	0
#define pm_runtime_resume_and_get(d)	0
#define pm_runtime_suspended(d)		false
#define pm_request_resume(d)		0
#endif
