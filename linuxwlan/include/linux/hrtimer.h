/* Timers of nanoseconds, by those of the kernel (which are as fine as its clock). */
#ifndef _LX_HRTIMER_H
#define _LX_HRTIMER_H
#include <sys/param.h>
#include <sys/timeout.h>
#include <linux/ktime.h>
enum hrtimer_restart { HRTIMER_NORESTART, HRTIMER_RESTART };
struct hrtimer { struct timeout t; };
#ifndef HRTIMER_MODE_REL
#define HRTIMER_MODE_REL	1
#endif
#ifndef CLOCK_MONOTONIC
#define CLOCK_MONOTONIC		3
#endif
/* (none of the drivers here has one start itself again by what it returns) */
#define hrtimer_setup(h, f, c, m)	timeout_set(&(h)->t, (void (*)(void *))(f), h)
#define hrtimer_start(h, ns, m)		timeout_add_nsec(&(h)->t, ktime_to_ns(ns))
#define hrtimer_cancel(h)		timeout_del_barrier(&(h)->t)
#define hrtimer_active(h)		timeout_pending(&(h)->t)
#endif
