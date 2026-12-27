/*
 * Threads that do what Linux's wireless drivers put off: work queues,
 * tasklets, NAPI polls, the second halves of interrupts; and waiting.
 *
 * All kernel code of FreeTNU that is C runs one at a time, from where it
 * starts to where it sleeps (freetnu/kern_mutex.c), so what is kept here
 * needs no lock.
 */
#include "../include/lx.h"
#include <sys/proc.h>
#include <sys/kthread.h>
#include <linux/kthread.h>
#undef kthread_create
#include <linux/interrupt.h>
#include <linux/netdevice.h>
#include <freetnu.h>
#include "core.h"

#define LX_THREADS	4

struct workqueue_struct {
	struct taskq	*tq;
	struct { struct work_struct *work; struct proc *p; int again; } now[LX_THREADS];
};
struct workqueue_struct *system_wq;
static struct workqueue_struct *soft_wq;	/* tasklets, polls, interrupts */

struct workqueue_struct *
lx_workqueue(int threads)
{
	struct workqueue_struct *q = kzalloc(sizeof(*q), GFP_KERNEL);

	if (q == NULL)
		return (NULL);
	q->tq = taskq_create("lxwork", min(threads, LX_THREADS), IPL_TTY, 0);
	if (q->tq == NULL) {
		kfree(q);
		return (NULL);
	}
	return (q);
}

int
lx_work_start(void)
{
	system_wq = lx_workqueue(3);
	soft_wq = lx_workqueue(1);
	return (system_wq == NULL || soft_wq == NULL ? ENOMEM : 0);
}

void
lx_wait(const volatile void *chan, long ticks)
{
	if (!freetnu_can_sleep()) {
		delay(100);
		return;
	}
	/* (now and then a look without having been woken) */
	tsleep_nsec(chan, PWAIT, "lxwait",
	    ticks <= 0 || ticks > hz ? SEC_TO_NSEC(1) : (uint64_t)ticks * (1000000000ULL / hz));
}

static int
running(struct workqueue_struct *q, struct work_struct *w)
{
	int i;

	for (i = 0; i < LX_THREADS; i++)
		if (q->now[i].work == w)
			return (i);
	return (-1);
}

/* The work itself may be freed by its function: it is not touched after. */
static void
work_run(void *arg)
{
	struct work_struct *w = arg;
	struct workqueue_struct *q = w->wq;
	int i;

	/* never twice at the same time */
	if ((i = running(q, w)) >= 0) {
		q->now[i].again = 1;
		return;
	}
	for (i = 0; i < LX_THREADS - 1 && q->now[i].p != NULL; i++)
		;
	q->now[i].work = w;
	q->now[i].p = curproc;
	do {
		q->now[i].again = 0;
		w->func(w);
	} while (q->now[i].again);
	q->now[i].work = NULL;
	q->now[i].p = NULL;
	wakeup(&q->now);
}

static void
not_running(struct workqueue_struct *q, struct work_struct *w, int cancel)
{
	int i;

	while ((i = running(q, w)) >= 0 && q->now[i].p != curproc) {
		if (cancel)
			q->now[i].again = 0;
		lx_wait(&q->now, 0);
	}
}

void
lx_work_init(struct work_struct *w, work_func_t f)
{
	w->func = f;
	w->wq = NULL;
	task_set(&w->task, work_run, w);
}

bool
queue_work(struct workqueue_struct *q, struct work_struct *w)
{
	if (q == NULL || w->func == NULL)
		return (false);
	if (task_pending(&w->task))
		return (false);
	w->wq = q;
	return (task_add(q->tq, &w->task));
}

bool
cancel_work(struct work_struct *w)
{
	int i;

	if (w->wq == NULL)
		return (false);
	if ((i = running(w->wq, w)) >= 0)
		w->wq->now[i].again = 0;
	return (task_del(w->wq->tq, &w->task));
}

bool
cancel_work_sync(struct work_struct *w)
{
	bool was = cancel_work(w);

	if (w->wq != NULL)
		not_running(w->wq, w, 1);
	return (was);
}

bool
flush_work(struct work_struct *w)
{
	bool was = false;
	int i;

	if (w->wq == NULL)
		return (false);
	while (task_pending(&w->task)) {
		/* by the only thread that could do it? */
		if ((i = running(w->wq, w)) >= 0 && w->wq->now[i].p == curproc)
			return (was);
		was = true;
		lx_wait(&w->wq->now, 1);
	}
	not_running(w->wq, w, 0);
	return (was);
}

bool
lx_work_busy(struct work_struct *w)
{
	return (task_pending(&w->task) || (w->wq != NULL && running(w->wq, w) >= 0));
}

struct barrier { struct work_struct work; int done; };

static void
barrier_run(struct work_struct *w)
{
	struct barrier *b = container_of(w, struct barrier, work);

	b->done = 1;
	wakeup(b);
}

/* What was queued before this has run when it returns. */
void
flush_workqueue(struct workqueue_struct *q)
{
	struct barrier b;
	int i, mine = 0, tries;

	if (q == NULL)
		return;
	for (i = 0; i < LX_THREADS; i++)
		mine |= q->now[i].p == curproc;
	if (mine)
		return;
	lx_work_init(&b.work, barrier_run);
	b.done = 0;
	queue_work(q, &b.work);
	while (!b.done)
		lx_wait(&b, 0);
	not_running(q, &b.work, 0);
	/* the other threads may be at an earlier one still */
	for (i = 0; i < LX_THREADS; i++) {
		struct work_struct *w = q->now[i].work;

		for (tries = 0; w != NULL && q->now[i].work == w && tries < 3000; tries++)
			lx_wait(&q->now, max(1, hz / 1000));
	}
}

void
destroy_workqueue(struct workqueue_struct *q)
{
	if (q == NULL)
		return;
	flush_workqueue(q);
	taskq_destroy(q->tq);
	kfree(q);
}

/* ---- after a time ---- */

static void
dwork_time(void *arg)
{
	struct delayed_work *d = arg;

	queue_work(d->wq, &d->work);
}

void
lx_dwork_init(struct delayed_work *d, work_func_t f)
{
	lx_work_init(&d->work, f);
	timeout_set(&d->timer, dwork_time, d);
	d->wq = NULL;
}

bool
queue_delayed_work(struct workqueue_struct *q, struct delayed_work *d, unsigned long ticks)
{
	if (q == NULL || d->work.func == NULL || timeout_pending(&d->timer) || work_pending(&d->work))
		return (false);
	d->wq = q;
	if (ticks == 0)
		return (queue_work(q, &d->work));
	d->work.wq = q;
	timeout_add(&d->timer, (int)min(ticks, 0x7fffffffUL));
	return (true);
}

bool
mod_delayed_work(struct workqueue_struct *q, struct delayed_work *d, unsigned long ticks)
{
	bool was = cancel_delayed_work(d);

	queue_delayed_work(q, d, ticks);
	return (was);
}

bool
cancel_delayed_work(struct delayed_work *d)
{
	bool was = timeout_del(&d->timer);

	return (cancel_work(&d->work) || was);
}

bool
cancel_delayed_work_sync(struct delayed_work *d)
{
	bool was = false;

	if (d->work.func == NULL)
		return (false);
	do {
		was |= cancel_delayed_work(d);
		if (d->work.wq != NULL)
			not_running(d->work.wq, &d->work, 1);
		/* (it may have asked for itself again) */
	} while (delayed_work_pending(d));
	return (was);
}

bool
flush_delayed_work(struct delayed_work *d)
{
	if (timeout_del(&d->timer))
		queue_work(d->wq, &d->work);
	return (flush_work(&d->work));
}

/* ---- tasklets ---- */

static void
tasklet_run(void *arg)
{
	struct tasklet_struct *t = arg;

	if (atomic_read(&t->count) != 0) {
		t->waiting = 1;
		return;
	}
	t->runs = curproc;
	if (t->callback != NULL)
		t->callback(t);
	else if (t->func != NULL)
		t->func(t->data);
	t->runs = NULL;
	wakeup(t);
}

static void
tasklet_new(struct tasklet_struct *t)
{
	memset(t, 0, sizeof(*t));
	task_set(&t->task, tasklet_run, t);
}

void
tasklet_init(struct tasklet_struct *t, void (*f)(unsigned long), unsigned long data)
{
	tasklet_new(t);
	t->func = f;
	t->data = data;
}

void
tasklet_setup(struct tasklet_struct *t, void (*f)(struct tasklet_struct *))
{
	tasklet_new(t);
	t->callback = f;
}

void
tasklet_schedule(struct tasklet_struct *t)
{
	task_add(soft_wq->tq, &t->task);
}

static void
tasklet_done(struct tasklet_struct *t)
{
	while (t->runs != NULL && t->runs != curproc)
		lx_wait(t, 1);
}

void
tasklet_kill(struct tasklet_struct *t)
{
	if (t->task.t_func == NULL)
		return;
	task_del(soft_wq->tq, &t->task);
	t->waiting = 0;
	tasklet_done(t);
	task_del(soft_wq->tq, &t->task);
}

void
tasklet_disable(struct tasklet_struct *t)
{
	atomic_inc(&t->count);
	tasklet_done(t);
}

void
tasklet_enable(struct tasklet_struct *t)
{
	if (atomic_dec_and_test(&t->count) && t->waiting) {
		t->waiting = 0;
		tasklet_schedule(t);
	}
}

/* ---- polling for received frames ---- */

struct net_device *
lx_alloc_netdev(size_t n)
{
	struct net_device *d = kzalloc(sizeof(*d) + n, GFP_KERNEL);

	if (d != NULL) {
		INIT_LIST_HEAD(&d->napis);
		d->priv = d + 1;
	}
	return (d);
}

void
free_netdev(struct net_device *d)
{
	kfree(d);
}

static void
napi_run(void *arg)
{
	struct napi_struct *n = arg;
	int done;

	if ((n->state & (NAPI_ON | NAPI_WANTED)) != (NAPI_ON | NAPI_WANTED))
		return;
	n->state = (n->state & ~(NAPI_WANTED | NAPI_DONE)) | NAPI_RUNS;
	done = n->poll(n, n->weight);
	n->state &= ~NAPI_RUNS;
	/* it did not say that it was finished: there is more */
	if (done >= n->weight && !(n->state & NAPI_DONE))
		n->state |= NAPI_WANTED;
	if ((n->state & (NAPI_ON | NAPI_WANTED)) == (NAPI_ON | NAPI_WANTED))
		task_add(soft_wq->tq, &n->task);
	wakeup(n);
}

void
netif_napi_add(struct net_device *d, struct napi_struct *n, int (*poll)(struct napi_struct *, int))
{
	memset(n, 0, sizeof(*n));
	INIT_LIST_HEAD(&n->rx_list);
	n->dev = d;
	n->poll = poll;
	n->weight = NAPI_POLL_WEIGHT;
	task_set(&n->task, napi_run, n);
}

void
netif_napi_del(struct napi_struct *n)
{
	if (n->poll == NULL)
		return;
	napi_disable(n);
	n->poll = NULL;
}

void
napi_enable(struct napi_struct *n)
{
	n->state |= NAPI_ON;
	if (n->state & NAPI_WANTED)
		task_add(soft_wq->tq, &n->task);
}

void
napi_synchronize(struct napi_struct *n)
{
	while ((n->state & NAPI_RUNS) && soft_wq->now[0].p != curproc)
		lx_wait(n, 1);
}

void
napi_disable(struct napi_struct *n)
{
	n->state &= ~NAPI_ON;
	task_del(soft_wq->tq, &n->task);
	napi_synchronize(n);
	n->state &= ~NAPI_WANTED;
}

bool
napi_schedule(struct napi_struct *n)
{
	bool was = (n->state & NAPI_WANTED) != 0;

	if (!(n->state & NAPI_ON))
		return (false);
	n->state |= NAPI_WANTED;
	if (!(n->state & NAPI_RUNS))
		task_add(soft_wq->tq, &n->task);
	return (!was);
}

/* False: it was asked for again meanwhile, and will run again by itself. */
bool
napi_complete_done(struct napi_struct *n, int done)
{
	n->state |= NAPI_DONE;
	return (!(n->state & NAPI_WANTED));
}

/* ---- interrupts ---- */

#define LX_IRQS	24	/* (four cards with some vectors each) */
static struct lx_irq {
	void		*cookie;	/* of the bus */
	struct device	*dev;		/* it goes with this one */
	irq_handler_t	 handler, thread;
	void		*arg;
	struct task	 task;
	int		 used, off, missed;
	int		 tells, had;	/* lx_irq_had() */
	struct proc	*runs;
} irqs[LX_IRQS + 1];

static void
irq_thread(void *a)
{
	struct lx_irq *q = a;

	if (!q->used)
		return;
	q->runs = curproc;
	q->thread((int)(q - irqs), q->arg);
	q->runs = NULL;
	wakeup(q);
}

/*
 * The handlers of Linux's drivers say of every call that there was work: they
 * only put it off. The kernel, however, also calls them when no message has
 * come for a while, to find cards whose messages get lost (drivers/irq.rs),
 * and would ask every quiet card a thousand times a second. So these drivers
 * say here what was in the registers.
 */
void
lx_irq_had(unsigned int i, u32 what)
{
	if (i == 0 || i > LX_IRQS)
		return;
	irqs[i].tells = 1;
	if (what != 0)
		irqs[i].had = 1;
}

/* The interrupt of the bus (core/pci.c). */
int
lx_irq_came(void *a)
{
	struct lx_irq *q = a;
	int r, had = q->had;

	if (q->handler == NULL && q->thread == NULL)
		return (0);
	if (q->off > 0) {
		q->missed = 1;
		return (1);
	}
	r = q->handler != NULL ? q->handler((int)(q - irqs), q->arg) : IRQ_WAKE_THREAD;
	if (r == IRQ_WAKE_THREAD && q->thread != NULL)
		task_add(soft_wq->tq, &q->task);
	/* (what was put off tells it when it has run: the answer is for the time before) */
	if (freetnu_irq_asked() && q->tells) {
		had |= q->had;
		q->had = 0;
		return (had);
	}
	q->had = 0;
	return (r != IRQ_NONE);
}

/* A number for the interrupt of a device. */
int
lx_irq_number(void)
{
	int i;

	for (i = 1; i <= LX_IRQS; i++)
		if (!irqs[i].used) {
			memset(&irqs[i], 0, sizeof(irqs[i]));
			irqs[i].used = 1;
			return (i);
		}
	return (0);
}

void
lx_irq_done(int i)
{
	if (i > 0 && i <= LX_IRQS)
		irqs[i].used = 0;
}

static void irq_undo(void *p) { lx_free_irq((unsigned long)p, NULL); }

/* With a device: the interrupt goes with it (devm_). */
int
lx_request_irq(struct device *dev, unsigned int i, irq_handler_t h, irq_handler_t t, unsigned long flags, void *arg)
{
	struct lx_irq *q = &irqs[i];

	if (i == 0 || i > LX_IRQS || !q->used || q->cookie != NULL)
		return (-EINVAL);
	q->handler = h;
	q->thread = t;
	q->arg = arg;
	q->off = (flags & IRQF_NO_AUTOEN) != 0;
	q->missed = 0;
	task_set(&q->task, irq_thread, q);
	q->cookie = lx_pci_irq(i, lx_irq_came, q);
	if (q->cookie == NULL) {
		q->handler = q->thread = NULL;
		return (-EINVAL);
	}
	q->dev = NULL;
	if (dev != NULL) {
		if (lx_devm_add(dev, (void *)(unsigned long)i, irq_undo) != 0)
			return (-ENOMEM);
		q->dev = dev;
	}
	return (0);
}

void
synchronize_irq(unsigned int i)
{
	struct lx_irq *q = &irqs[i];

	if (i == 0 || i > LX_IRQS)
		return;
	while ((q->runs != NULL && q->runs != curproc) || (task_pending(&q->task) && soft_wq->now[0].p != curproc))
		lx_wait(q, 1);
}

void
lx_free_irq(unsigned int i, void *arg)
{
	struct lx_irq *q = &irqs[i];

	if (i == 0 || i > LX_IRQS || q->cookie == NULL)
		return;
	lx_pci_irq_off(q->cookie);
	q->cookie = NULL;
	if (q->dev != NULL)
		lx_devm_forget(q->dev, (void *)(unsigned long)i);
	q->dev = NULL;
	synchronize_irq(i);
	q->handler = q->thread = NULL;
}

void
disable_irq_nosync(unsigned int i)
{
	if (i > 0 && i <= LX_IRQS)
		irqs[i].off++;
}

void
disable_irq(unsigned int i)
{
	disable_irq_nosync(i);
	synchronize_irq(i);
}

void
enable_irq(unsigned int i)
{
	struct lx_irq *q = &irqs[i];

	if (i == 0 || i > LX_IRQS || q->off == 0 || --q->off > 0)
		return;
	if (q->missed) {
		q->missed = 0;
		lx_irq_came(q);
	}
}

/* ---- threads of a driver's own ---- */

struct lx_thread {
	struct lx_thread *next;
	struct proc	*p;
	int		(*fn)(void *);
	void		*arg;
	int		 asked;		/* 1: to park, 2: to stop */
	int		 woken, parked, over;
};
static struct lx_thread *threads;

static struct lx_thread *
this_thread(void)
{
	struct lx_thread *t;

	for (t = threads; t != NULL && t->p != curproc; t = t->next)
		;
	KASSERT(t != NULL);
	return (t);
}

static void
thread_main(void *a)
{
	struct lx_thread *t = a;

	t->p = curproc;
	(void)t->fn(t->arg);
	t->over = 1;
	wakeup(&t->over);
	kthread_exit(0);
}

struct proc *
lx_thread_run(int (*fn)(void *), void *arg, const char *fmt, ...)
{
	struct lx_thread *t = kzalloc(sizeof(*t), GFP_KERNEL);
	char name[MAXCOMLEN + 1];
	va_list ap;

	if (t == NULL)
		return (ERR_PTR(-ENOMEM));
	va_start(ap, fmt);
	vsnprintf(name, sizeof(name), fmt, ap);
	va_end(ap);
	t->fn = fn;
	t->arg = arg;
	t->next = threads;
	threads = t;
	if (kthread_create(thread_main, t, NULL, name) != 0) {
		threads = t->next;
		kfree(t);
		return (ERR_PTR(-ENOMEM));
	}
	return ((struct proc *)t);
}

void
lx_thread_wake(struct proc *h)
{
	struct lx_thread *t = (struct lx_thread *)h;

	t->woken = 1;
	wakeup(t);
}

void
lx_schedule(void)
{
	struct lx_thread *t;

	for (t = threads; t != NULL && t->p != curproc; t = t->next)
		;
	if (t == NULL) {
		/* one that waits for the card, and looks again by itself */
		tsleep_nsec(&threads, PWAIT, "lxsched", MSEC_TO_NSEC(1));
		return;
	}
	while (!t->woken)
		tsleep_nsec(t, PWAIT, "lxidle", INFSLP);
	t->woken = 0;
}

bool lx_thread_asked(int what) { return ((this_thread()->asked & what) != 0); }

void
lx_thread_parkme(void)
{
	struct lx_thread *t = this_thread();

	while ((t->asked & 3) == 1) {
		t->parked = 1;
		wakeup(&t->parked);
		tsleep_nsec(&t->asked, PWAIT, "lxpark", INFSLP);
	}
	t->parked = 0;
}

void
lx_thread_park(struct proc *h, int on)
{
	struct lx_thread *t = (struct lx_thread *)h;

	if (!on) {
		t->asked &= ~1;
		wakeup(&t->asked);
		return;
	}
	t->asked |= 1;
	lx_thread_wake(h);
	while (!t->parked && !t->over && t->p != curproc)
		lx_wait(&t->parked, 0);
}

void
lx_thread_stop(struct proc *h)
{
	struct lx_thread *t = (struct lx_thread *)h;
	struct lx_thread **q;

	t->asked |= 2;
	lx_thread_wake(h);
	wakeup(&t->asked);
	while (!t->over)
		lx_wait(&t->over, 0);
	for (q = &threads; *q != NULL; q = &(*q)->next)
		if (*q == t) {
			*q = t->next;
			break;
		}
	kfree(t);
}
