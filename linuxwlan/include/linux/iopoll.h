#ifndef _LINUX_IOPOLL_H
#define _LINUX_IOPOLL_H

#include <linux/ktime.h>
#include <linux/delay.h>
#include <linux/errno.h>

/* `op' until `cond' holds, asking every `us' and giving up after `timeout' microseconds. */
#define lx_poll(op, val, cond, us, timeout, first, wait, ...)			\
({										\
	u64 us_ = (us), t_ = (timeout);						\
	ktime_t end_ = ktime_add_us(ktime_get(), t_);				\
	if ((first) && us_ != 0) wait(us_);					\
	for (;;) {								\
		(val) = op(__VA_ARGS__);					\
		if (cond) break;						\
		if (t_ != 0 && ktime_compare(ktime_get(), end_) > 0) {		\
			(val) = op(__VA_ARGS__);				\
			break;							\
		}								\
		if (us_ != 0) wait(us_);					\
		cpu_relax();							\
	}									\
	(cond) ? 0 : -ETIMEDOUT;						\
})
static inline void lx_poll_sleep(u64 us) { usleep_range(us / 4 + 1, us); }
static inline void lx_poll_spin(u64 us) { udelay(us); }

#define read_poll_timeout(op, v, c, us, t, first, ...)		lx_poll(op, v, c, us, t, first, lx_poll_sleep, __VA_ARGS__)
#define read_poll_timeout_atomic(op, v, c, us, t, first, ...)	lx_poll(op, v, c, us, t, first, lx_poll_spin, __VA_ARGS__)
#define readx_poll_timeout(op, a, v, c, us, t)		read_poll_timeout(op, v, c, us, t, false, a)
#define readx_poll_timeout_atomic(op, a, v, c, us, t)	read_poll_timeout_atomic(op, v, c, us, t, false, a)
#define readl_poll_timeout(a, v, c, us, t)		readx_poll_timeout(readl, a, v, c, us, t)
#define readl_poll_timeout_atomic(a, v, c, us, t)	readx_poll_timeout_atomic(readl, a, v, c, us, t)

#endif
