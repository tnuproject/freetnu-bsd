/* Threads of a driver's own (core/work.c). */
#ifndef _LX_KTHREAD_H
#define _LX_KTHREAD_H
#include <linux/types.h>
#include <linux/err.h>
#include <linux/sched.h>
/* (what a driver has as its thread, a struct proc, is a struct lx_thread for core/work.c) */
struct proc;
struct proc *lx_thread_run(int (*)(void *), void *, const char *, ...);
void	lx_thread_park(struct proc *, int);
void	lx_thread_stop(struct proc *);
void	lx_thread_wake(struct proc *);
bool	lx_thread_asked(int);		/* the thread itself: park (1), stop (2)? */
void	lx_thread_parkme(void);
void	lx_schedule(void);
#define kthread_run(f, a, ...)	lx_thread_run(f, a, __VA_ARGS__)
#define kthread_park(t)		lx_thread_park(t, 1)
#define kthread_unpark(t)	lx_thread_park(t, 0)
#define kthread_stop(t)		lx_thread_stop(t)
#define kthread_should_park()	lx_thread_asked(1)
#define kthread_should_stop()	lx_thread_asked(2)
#define kthread_parkme()	lx_thread_parkme()
#define wake_up_process(t)	lx_thread_wake(t)
#define sched_set_fifo_low(t)	do { } while (0)
/* (a wake-up is remembered, so nothing has to be said before a wait) */
#define schedule()		lx_schedule()
#define set_current_state(s)	do { } while (0)
#define __set_current_state(s)	do { } while (0)
#endif
