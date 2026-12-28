/* Locks, waiting, queues of tasks and timers for FreeBSD's drivers. */
#define FB_CORE
#include "../include/fb.h"
#include <freetnu.h>

/*
 * A lock that may be slept with. The kernel's threads take turns by
 * themselves, so a lock is hardly ever waited for; it may be taken again by
 * who has it, whatever the driver said about that.
 */
void
fb_lock_init(struct fb_lk *l, const char *name, int kind)
{
	memset(l, 0, sizeof(*l));
	rw_init(&l->rw, name != NULL ? name : "fb");
	mtx_init(&l->mx, IPL_HIGH);
	l->kind = kind;
	l->ready = 1;
}

void fb_lock_destroy(struct fb_lk *l) { l->ready = 0; }

void
fb_lock(struct fb_lk *l)
{
	if (l->kind & FB_SPIN) {
		if (l->owner == curproc && l->depth > 0) {
			l->depth++;
			return;
		}
		mtx_enter(&l->mx);
	} else {
		if (l->owner == curproc) {
			l->depth++;
			return;
		}
		rw_enter_write(&l->rw);
	}
	l->owner = curproc;
	l->depth = 1;
}

int
fb_trylock(struct fb_lk *l)
{
	if (l->owner == curproc) {
		l->depth++;
		return (1);
	}
	if (l->kind & FB_SPIN ? mtx_enter_try(&l->mx) == 0 : rw_enter(&l->rw, RW_WRITE | RW_NOSLEEP) != 0)
		return (0);
	l->owner = curproc;
	l->depth = 1;
	return (1);
}

void
fb_unlock(struct fb_lk *l)
{
	if (l->owner != curproc || l->depth <= 0)
		panic("%s: a lock is given back by who has not got it", fb_family);
	if (--l->depth > 0)
		return;
	l->owner = NULL;
	if (l->kind & FB_SPIN)
		mtx_leave(&l->mx);
	else
		rw_exit_write(&l->rw);
}

/* several readers: one at a time will do */
void fb_slock(struct fb_lk *l) { fb_lock(l); }
void fb_sunlock(struct fb_lk *l) { fb_unlock(l); }
void fb_anyunlock(struct fb_lk *l) { fb_unlock(l); }
int fb_owned(const struct fb_lk *l) { return (l->owner == curproc); }

int
fb_sleep(const volatile void *chan, struct fb_lk *l, const char *what, int t)
{
	uint64_t ns = t <= 0 ? INFSLP : MAX((uint64_t)t * (1000000000ULL / hz), 1);
	int e, depth;

	if (what == NULL)
		what = "fb";
	if (l == NULL)
		return (tsleep_nsec(chan, PWAIT, what, ns));
	depth = l->depth;
	l->owner = NULL;
	l->depth = 0;
	if (l->kind & FB_SPIN)
		e = msleep_nsec(chan, &l->mx, PWAIT, what, ns);
	else
		e = rwsleep_nsec(chan, &l->rw, PWAIT, what, ns);
	l->owner = curproc;
	l->depth = depth;
	return (e);
}

/* DELAY(): where a thread may sleep, longer waits do not keep the processor. */
void
fb_delay(int us)
{
	static int nothing;

	if (us >= 1000 && !cold && freetnu_can_sleep())
		tsleep_nsec(&nothing, PWAIT, "delay", (uint64_t)us * 1000);
	else
		freetnu_delay(us);
}

/* ---- queues of tasks: one thread each ---- */

struct fb_taskq {
	struct mutex	 mx;
	TAILQ_HEAD(, fb_task) q;
	struct fb_task	*runs;
	struct proc	*who;
	char		 name[24];
	int		 begun, ends, blocked;
};
struct fb_taskq *fb_taskq_thread;

static void
taskq_loop(void *a)
{
	struct fb_taskq *q = a;
	struct fb_task *t;
	int n;

	q->who = curproc;
	mtx_enter(&q->mx);
	for (;;) {
		while ((t = q->blocked ? NULL : TAILQ_FIRST(&q->q)) == NULL && !q->ends)
			msleep_nsec(q, &q->mx, PWAIT, "fbtask", INFSLP);
		if (t == NULL)
			break;
		TAILQ_REMOVE(&q->q, t, link);
		n = t->pending;
		t->pending = 0;
		q->runs = t;
		mtx_leave(&q->mx);
		(*t->fn)(t->ctx, n);
		/* (the task may be gone now) */
		mtx_enter(&q->mx);
		q->runs = NULL;
		wakeup(&q->runs);
	}
	q->ends = 2;
	mtx_leave(&q->mx);
	wakeup(&q->ends);
	kthread_exit(0);
}

struct fb_taskq *
fb_taskq_create(const char *name)
{
	struct fb_taskq *q = malloc(sizeof(*q), M_DEVBUF, M_WAITOK | M_ZERO);

	mtx_init(&q->mx, IPL_HIGH);
	TAILQ_INIT(&q->q);
	strlcpy(q->name, name, sizeof(q->name));
	return (q);
}

int
fb_taskq_threads(struct fb_taskq **qp, int n, const char *fmt, ...)
{
	struct fb_taskq *q = *qp;
	va_list ap;

	if (q == NULL)
		return (EINVAL);
	if (q->begun)
		return (0);
	if (fmt != NULL) {
		va_start(ap, fmt);
		vsnprintf(q->name, sizeof(q->name), fmt, ap);
		va_end(ap);
	}
	q->begun = 1;
	if (kthread_create(taskq_loop, q, NULL, q->name) != 0) {
		q->begun = 0;
		return (ENOMEM);
	}
	return (0);
}

void
fb_taskq_free(struct fb_taskq *q)
{
	if (q == NULL)
		return;
	mtx_enter(&q->mx);
	q->blocked = 0;
	q->ends = MAX(q->ends, 1);
	wakeup(q);
	while (q->begun && q->ends != 2 && q->who != curproc)
		msleep_nsec(&q->ends, &q->mx, PWAIT, "fbfree", INFSLP);
	mtx_leave(&q->mx);
	if (q->who != curproc)
		free(q, M_DEVBUF, sizeof(*q));
}

int
fb_enqueue(struct fb_taskq *q, struct fb_task *t)
{
	if (q == NULL)
		return (EINVAL);
	mtx_enter(&q->mx);
	if (t->pending++ == 0) {
		TAILQ_INSERT_TAIL(&q->q, t, link);
		wakeup(q);
	}
	mtx_leave(&q->mx);
	return (0);
}

int
fb_cancel(struct fb_taskq *q, struct fb_task *t, u_int *was)
{
	int r;

	if (q == NULL)
		return (0);
	mtx_enter(&q->mx);
	if (was != NULL)
		*was = t->pending;
	if (t->pending > 0) {
		TAILQ_REMOVE(&q->q, t, link);
		t->pending = 0;
	}
	r = q->runs == t ? EBUSY : 0;
	mtx_leave(&q->mx);
	return (r);
}

/* until it neither waits nor runs */
void
fb_drain(struct fb_taskq *q, struct fb_task *t)
{
	if (q == NULL || q->who == curproc || !q->begun)
		return;
	mtx_enter(&q->mx);
	while (t->pending > 0 || q->runs == t)
		msleep_nsec(&q->runs, &q->mx, PWAIT, "fbdrain", MSEC_TO_NSEC(20));
	mtx_leave(&q->mx);
}

void
fb_drain_all(struct fb_taskq *q)
{
	if (q == NULL || q->who == curproc || !q->begun)
		return;
	mtx_enter(&q->mx);
	while (!q->blocked && (!TAILQ_EMPTY(&q->q) || q->runs != NULL))
		msleep_nsec(&q->runs, &q->mx, PWAIT, "fbdrain", MSEC_TO_NSEC(20));
	mtx_leave(&q->mx);
}

void
fb_taskq_block(struct fb_taskq *q, int on)
{
	mtx_enter(&q->mx);
	q->blocked = on;
	if (!on)
		wakeup(q);
	mtx_leave(&q->mx);
}

int fb_taskq_member(struct fb_taskq *q) { return (q->who == curproc); }

/* ---- timers: the clock puts them in a queue of their own ---- */

static struct fb_taskq *timers;

static struct fb_taskq *
timer_queue(void)
{
	if (timers == NULL) {
		timers = fb_taskq_create("fbtimer");
		fb_taskq_threads(&timers, 1, "%stimer", fb_family);
	}
	return (timers);
}

static void
callout_time(void *a)
{
	struct fb_callout *c = a;

	fb_enqueue(timers, &c->task);
}

static void
callout_run(void *a, int n)
{
	struct fb_callout *c = a;
	struct fb_lk *l = c->lock;
	void (*fn)(void *) = c->fn;
	void *arg = c->arg;
	int unlocks = c->unlocks;

	if (l != NULL)
		fb_lock(l);
	/* stopped, or set again, while this waited for the lock */
	if (c->pending && !timeout_pending(&c->to)) {
		c->pending = 0;
		(*fn)(arg);
		if (unlocks)
			return;
	}
	if (l != NULL)
		fb_unlock(l);
}

void
fb_callout_init(struct fb_callout *c, struct fb_lk *l, int unlocks)
{
	memset(c, 0, sizeof(*c));
	timer_queue();
	timeout_set(&c->to, callout_time, c);
	c->task.fn = callout_run;
	c->task.ctx = c;
	c->lock = l;
	c->unlocks = unlocks;
	c->ready = 1;
}

int
fb_callout_reset(struct fb_callout *c, int t, void (*fn)(void *), void *arg)
{
	int was = c->pending;

	if (!c->ready)
		fb_callout_init(c, NULL, 0);
	timeout_del(&c->to);
	fb_cancel(timers, &c->task, NULL);
	c->fn = fn;
	c->arg = arg;
	c->pending = c->active = 1;
	timeout_add(&c->to, MAX(t, 1));
	return (was);
}

int
fb_callout_stop(struct fb_callout *c, int drain)
{
	int was = c->pending;

	if (!c->ready)
		return (0);
	timeout_del(&c->to);
	fb_cancel(timers, &c->task, NULL);
	c->pending = c->active = 0;
	if (drain)
		fb_drain(timers, &c->task);
	return (was);
}

static void
tt_time(void *a)
{
	struct fb_timeout_task *t = a;

	t->waits = 0;
	fb_enqueue(t->q, &t->t);
}

void
fb_timeout_task_init(struct fb_taskq *q, struct fb_timeout_task *t, void (*fn)(void *, int), void *arg)
{
	memset(t, 0, sizeof(*t));
	t->t.fn = fn;
	t->t.ctx = arg;
	t->q = q;
	timeout_set(&t->to, tt_time, t);
	t->ready = 1;
}

int
fb_enqueue_timeout(struct fb_taskq *q, struct fb_timeout_task *t, int ticks)
{
	int was = t->waits;

	t->q = q;
	if (ticks == 0) {
		timeout_del(&t->to);
		t->waits = 0;
		fb_enqueue(q, &t->t);
	} else {
		t->waits = 1;
		timeout_add(&t->to, ticks < 0 ? -ticks : ticks);
	}
	return (was);
}

int
fb_cancel_timeout(struct fb_taskq *q, struct fb_timeout_task *t, u_int *was)
{
	int w = t->waits, e;
	u_int n = 0;

	if (!t->ready)
		return (0);
	timeout_del(&t->to);
	t->waits = 0;
	e = fb_cancel(q, &t->t, &n);
	if (was != NULL)
		*was = n + w;
	return (e);
}

void
fb_drain_timeout(struct fb_taskq *q, struct fb_timeout_task *t)
{
	while (t->waits)
		tsleep_nsec(t, PWAIT, "fbdrain", MSEC_TO_NSEC(10));
	fb_drain(q, &t->t);
}

int
fb_thread(void (*fn)(void *), void *arg, const char *name)
{
	return (kthread_create(fn, arg, NULL, name));
}

/* ---- what happens when the image is loaded ---- */

int kmod_init(void);
int
kmod_init(void)
{
	fb_taskq_thread = fb_taskq_create("thread");
	fb_taskq_threads(&fb_taskq_thread, 1, "%stask", fb_family);
	timer_queue();
	fb_start();
	return (0);
}

uint64_t
fb_uptime_sbt(void)
{
	uint64_t us = freetnu_uptime_us();

	return ((us / 1000000) << 32 | ((us % 1000000) << 32) / 1000000);
}

/* ---- semaphores ---- */

void
fb_sema_init(struct fb_sema *s, int n)
{
	mtx_init(&s->mx, IPL_NET);
	s->n = n;
}

void
fb_sema_post(struct fb_sema *s)
{
	mtx_enter(&s->mx);
	s->n++;
	wakeup_one(s);
	mtx_leave(&s->mx);
}

int
fb_sema_wait(struct fb_sema *s, int ticks)
{
	int e = 0;

	mtx_enter(&s->mx);
	while (s->n <= 0 && e == 0)
		e = msleep(s, &s->mx, PZERO, "fbsema", ticks);
	if (e == 0)
		s->n--;
	mtx_leave(&s->mx);
	return (e);
}

/* ---- numbers ---- */

long
fb_strtol(const char *s, char **end, int base)
{
	const char *from = s;
	long v = 0;
	int minus, any = 0, c;

	while (*s == ' ' || *s == '\t')
		s++;
	if ((minus = *s == '-') || *s == '+')
		s++;
	if ((base == 0 || base == 16) && s[0] == '0' && (s[1] | 0x20) == 'x') {
		s += 2;
		base = 16;
	} else if (base == 0)
		base = *s == '0' ? 8 : 10;
	for (;; s++, any = 1) {
		c = *s;
		if (c >= '0' && c <= '9')
			c -= '0';
		else if ((c | 0x20) >= 'a' && (c | 0x20) <= 'z')
			c = (c | 0x20) - 'a' + 10;
		else
			break;
		if (c >= base)
			break;
		v = v * base + c;
	}
	if (end != NULL)
		*end = (char *)(any ? s : from);
	return (minus ? -v : v);
}
