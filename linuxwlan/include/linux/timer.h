#ifndef _LINUX_TIMER_H
#define _LINUX_TIMER_H

#include <sys/param.h>
#include <sys/timeout.h>
#include <sys/kernel.h>
#include <linux/ktime.h>
#include <linux/jiffies.h>

/* struct timer_list is OpenBSD's struct timeout (the copy is made so) */
#define TIMER_DEFERRABLE	0
#define timer_setup(t, f, fl)	timeout_set(t, (void (*)(void *))(f), t)
#define timer_container_of(v, t, m) container_of(t, typeof(*v), m)
#define from_timer(v, t, m)	container_of(t, typeof(*v), m)
#define timer_delete_sync(t)	timeout_del_barrier(t)
#define timer_shutdown_sync(t)	timeout_del_barrier(t)
#define timer_delete(t)		timeout_del(t)
#define del_timer(t)		timeout_del(t)
#define del_timer_sync(t)	timeout_del_barrier(t)
#define timer_pending(t)	timeout_pending(t)

static inline int
mod_timer(struct timeout *t, unsigned long j)
{
	long n = (long)(j - jiffies);

	return (!timeout_add(t, n < 1 ? 1 : n));
}

#define round_jiffies(j)		(j)
#define round_jiffies_up(j)		(j)
#define round_jiffies_relative(j)	(j)
#define round_jiffies_up_relative(j)	(j)

#endif
