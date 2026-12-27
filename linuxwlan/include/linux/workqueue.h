/*
 * Work done later by a thread (core/work.c). Unlike the one the graphics
 * drivers use, cancelling and flushing wait for what is running, as Linux's
 * wireless drivers count on: they free what the work uses right after.
 */
#ifndef _LINUX_WORKQUEUE_H
#define _LINUX_WORKQUEUE_H

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/task.h>
#include <sys/timeout.h>
#include <linux/types.h>
#include <linux/bitops.h>
#include <linux/atomic.h>
#include <linux/lockdep.h>
#include <linux/timer.h>

struct work_struct;
typedef void (*work_func_t)(struct work_struct *);
struct workqueue_struct;
struct work_struct {
	struct task		 task;
	work_func_t		 func;
	struct workqueue_struct	*wq;
};
struct delayed_work {
	struct work_struct	 work;
	struct timeout		 timer;
	struct workqueue_struct	*wq;
};

extern struct workqueue_struct *system_wq;
#define system_highpri_wq		system_wq
#define system_unbound_wq		system_wq
#define system_long_wq			system_wq
#define system_dfl_wq			system_wq
#define system_percpu_wq		system_wq
#define system_power_efficient_wq	system_wq
#define system_freezable_wq		system_wq

#define WQ_HIGHPRI	(1 << 1)
#define WQ_FREEZABLE	(1 << 2)
#define WQ_UNBOUND	(1 << 3)
#define WQ_MEM_RECLAIM	(1 << 4)
#define WQ_CPU_INTENSIVE 0
#define WQ_SYSFS	0

struct workqueue_struct *lx_workqueue(int);
#define alloc_workqueue(n, f, m, ...)		lx_workqueue((m) == 1 ? 1 : 3)
#define alloc_ordered_workqueue(n, f, ...)	lx_workqueue(1)
#define create_singlethread_workqueue(n)	lx_workqueue(1)
#define create_workqueue(n)			lx_workqueue(1)
void	destroy_workqueue(struct workqueue_struct *);
void	flush_workqueue(struct workqueue_struct *);
#define drain_workqueue(q)	flush_workqueue(q)

void	lx_work_init(struct work_struct *, work_func_t);
bool	queue_work(struct workqueue_struct *, struct work_struct *);
bool	cancel_work(struct work_struct *);
bool	cancel_work_sync(struct work_struct *);
bool	flush_work(struct work_struct *);
bool	lx_work_busy(struct work_struct *);
void	lx_dwork_init(struct delayed_work *, work_func_t);
bool	queue_delayed_work(struct workqueue_struct *, struct delayed_work *, unsigned long);
bool	mod_delayed_work(struct workqueue_struct *, struct delayed_work *, unsigned long);
bool	cancel_delayed_work(struct delayed_work *);
bool	cancel_delayed_work_sync(struct delayed_work *);
bool	flush_delayed_work(struct delayed_work *);

#define INIT_WORK(w, f)			lx_work_init(w, f)
#define INIT_WORK_ONSTACK(w, f)		lx_work_init(w, f)
#define destroy_work_on_stack(w)	do { } while (0)
#define INIT_DELAYED_WORK(d, f)		lx_dwork_init(d, f)
#define INIT_DEFERRABLE_WORK(d, f)	lx_dwork_init(d, f)
#define work_pending(w)			task_pending(&(w)->task)
#define work_busy(w)			lx_work_busy(w)
#define delayed_work_pending(d)		(timeout_pending(&(d)->timer) || work_pending(&(d)->work))
#define to_delayed_work(w)		container_of(w, struct delayed_work, work)
#define schedule_work(w)		queue_work(system_wq, w)
#define schedule_delayed_work(d, t)	queue_delayed_work(system_wq, d, t)
#define queue_work_on(c, q, w)		queue_work(q, w)
#define disable_work_sync(w)		cancel_work_sync(w)
#define enable_work(w)			do { } while (0)
#define enable_delayed_work(d)		do { } while (0)
#define disable_delayed_work_sync(d)	cancel_delayed_work_sync(d)
#define flush_scheduled_work()		flush_workqueue(system_wq)

#endif
