/*
 * Waiting. Kernel code here is never interrupted by other kernel code: what
 * is looked at before going to sleep cannot change before the sleep.
 */
#ifndef _LINUX_WAIT_H
#define _LINUX_WAIT_H

#include <sys/param.h>
#include <sys/systm.h>
#include <linux/types.h>
#include <linux/errno.h>
#include <linux/jiffies.h>

typedef struct wait_queue_head { int unused; } wait_queue_head_t;
#define init_waitqueue_head(q)		((q)->unused = 0)
#define DECLARE_WAIT_QUEUE_HEAD(q)	struct wait_queue_head q = { 0 }
#define wake_up(q)			wakeup(q)
#define wake_up_all(q)			wakeup(q)
#define wake_up_interruptible(q)	wakeup(q)
#define wake_up_interruptible_all(q)	wakeup(q)
#define waitqueue_active(q)		1

/* Sleep on this channel for so many ticks at most (core/work.c). */
void	lx_wait(const volatile void *, long);

#define wait_event(q, cond)		do { while (!(cond)) lx_wait(&(q), 0); } while (0)
/*
 * The condition is looked at once each time round, and not again when it has
 * come true: ath10k sends its commands in there.
 */
#define wait_event_timeout(q, cond, t)						\
({										\
	long left_ = (t);							\
	unsigned long end_ = jiffies + left_;					\
	bool true_;								\
	for (;;) {								\
		true_ = (cond);							\
		left_ = (long)(end_ - jiffies);					\
		if (true_ || left_ <= 0)					\
			break;							\
		lx_wait(&(q), left_);						\
	}									\
	true_ ? (left_ > 0 ? left_ : 1L) : 0L;					\
})
#define wait_event_interruptible(q, c)		({ wait_event(q, c); 0; })
#define wait_event_interruptible_timeout(q, c, t) wait_event_timeout(q, c, t)
#define wait_event_lock_irq(q, c, l)						\
	do { while (!(c)) { spin_unlock_irq(&(l)); lx_wait(&(q), 1); spin_lock_irq(&(l)); } } while (0)

#endif
