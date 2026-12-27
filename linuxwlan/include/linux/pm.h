#ifndef _LINUX_PM_H
#define _LINUX_PM_H

#include <linux/completion.h>

struct device;
typedef struct pm_message { int event; } pm_message_t;
#define PM_EVENT_SUSPEND	2
#define PMSG_SUSPEND		((pm_message_t){ 2 })
#define PMSG_IS_AUTO(m)		0
struct dev_pm_ops {
	int (*prepare)(struct device *);
	int (*suspend)(struct device *);
	int (*resume)(struct device *);
	int (*freeze)(struct device *);
	int (*thaw)(struct device *);
	int (*poweroff)(struct device *);
	int (*restore)(struct device *);
	int (*suspend_late)(struct device *);
	int (*resume_early)(struct device *);
	int (*suspend_noirq)(struct device *);
	int (*resume_noirq)(struct device *);
	int (*runtime_suspend)(struct device *);
	int (*runtime_resume)(struct device *);
	int (*runtime_idle)(struct device *);
};
#define SET_SYSTEM_SLEEP_PM_OPS(s, r)	.suspend = (s), .resume = (r),
#define SYSTEM_SLEEP_PM_OPS(s, r)	.suspend = (s), .resume = (r),
#define SET_RUNTIME_PM_OPS(s, r, i)	.runtime_suspend = (s), .runtime_resume = (r), .runtime_idle = (i),
#define SIMPLE_DEV_PM_OPS(n, s, r)	const struct dev_pm_ops n = { .suspend = (s), .resume = (r) }
#define DEFINE_SIMPLE_DEV_PM_OPS(n, s, r) const struct dev_pm_ops n = { .suspend = (s), .resume = (r) }
#define EXPORT_SIMPLE_DEV_PM_OPS(n, s, r) const struct dev_pm_ops n = { .suspend = (s), .resume = (r) }
#define EXPORT_GPL_SIMPLE_DEV_PM_OPS(n, s, r) const struct dev_pm_ops n = { .suspend = (s), .resume = (r) }
#define EXPORT_DEV_PM_OPS(n)		const struct dev_pm_ops n
#define pm_ptr(p)			(p)
#define pm_sleep_ptr(p)			(p)
#define pm_wakeup_event(d, m)		do { } while (0)
#define pm_wakeup_hard_event(d)		do { } while (0)
#define pm_stay_awake(d)		do { } while (0)
#define pm_relax(d)			do { } while (0)

#endif
