/*
 * Interrupts. The handler of the driver runs where OpenBSD's would; its
 * second half, tasklets and NAPI polls are tasks of threads (core/irq.c).
 */
#ifndef _LINUX_INTERRUPT_H
#define _LINUX_INTERRUPT_H

#include <sys/task.h>
#include <machine/intr.h>
#include <linux/hardirq.h>
#include <linux/irqflags.h>
#include <linux/atomic.h>
#include <linux/irqreturn.h>
#include <linux/device.h>

#define IRQF_SHARED		0x0001
#define IRQF_ONESHOT		0x0002
#define IRQF_NO_AUTOEN		0x0004
#define IRQF_TRIGGER_NONE	0
#define IRQF_TRIGGER_RISING	0x1000
#define IRQF_TRIGGER_FALLING	0x2000
#define IRQF_TRIGGER_HIGH	0x4000
#define IRQ_NOTCONNECTED	(1U << 31)

typedef irqreturn_t (*irq_handler_t)(int, void *);

int	lx_request_irq(struct device *, unsigned int, irq_handler_t, irq_handler_t, unsigned long, void *);
void	lx_free_irq(unsigned int, void *);
void	disable_irq(unsigned int);
void	disable_irq_nosync(unsigned int);
void	enable_irq(unsigned int);
void	synchronize_irq(unsigned int);
void	lx_irq_had(unsigned int, u32);	/* (ours) what an interrupt had to tell; 0: nothing */
#define request_irq(i, h, f, n, a)			lx_request_irq(NULL, i, h, NULL, f, a)
#define request_threaded_irq(i, h, t, f, n, a)		lx_request_irq(NULL, i, h, t, f, a)
#define devm_request_irq(d, i, h, f, n, a)		lx_request_irq(d, i, h, NULL, f, a)
#define devm_request_threaded_irq(d, i, h, t, f, n, a)	lx_request_irq(d, i, h, t, f, a)
#define free_irq(i, a)					lx_free_irq(i, a)
#define devm_free_irq(d, i, a)				lx_free_irq(i, a)
#define irq_set_affinity_hint(i, m)			0
#define irq_set_status_flags(i, f)			do { } while (0)

struct tasklet_struct {
	void		(*func)(unsigned long);
	void		(*callback)(struct tasklet_struct *);
	unsigned long	  data;
	atomic_t	  count;
	struct task	  task;
	int		  waiting;	/* asked for while it was off */
	struct proc	 *runs;
};
#define from_tasklet(v, t, m)	container_of(t, typeof(*v), m)
void	tasklet_init(struct tasklet_struct *, void (*)(unsigned long), unsigned long);
void	tasklet_setup(struct tasklet_struct *, void (*)(struct tasklet_struct *));
void	tasklet_schedule(struct tasklet_struct *);
void	tasklet_kill(struct tasklet_struct *);
void	tasklet_disable(struct tasklet_struct *);
void	tasklet_enable(struct tasklet_struct *);
#define tasklet_disable_in_atomic tasklet_disable
#define tasklet_hi_schedule	tasklet_schedule

#endif
