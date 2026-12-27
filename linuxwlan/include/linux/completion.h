#ifndef _LINUX_COMPLETION_H
#define _LINUX_COMPLETION_H

#include <linux/wait.h>

struct completion { unsigned int done; wait_queue_head_t wait; };
#define init_completion(c)		((c)->done = 0)
#define reinit_completion(c)		((c)->done = 0)
#define DECLARE_COMPLETION_ONSTACK(c)	struct completion c = { 0 }
#define completion_done(c)		((c)->done != 0)

static inline void complete(struct completion *c) { if (c->done != ~0u) c->done++; wakeup(&c->wait); }
static inline void complete_all(struct completion *c) { c->done = ~0u; wakeup(&c->wait); }
static inline unsigned long
wait_for_completion_timeout(struct completion *c, unsigned long t)
{
	long left = wait_event_timeout(c->wait, c->done != 0, (long)min(t, 0x7fffffffUL));

	if (left != 0 && c->done != ~0u)
		c->done--;
	return (left);
}
static inline void
wait_for_completion(struct completion *c)
{
	while (wait_for_completion_timeout(c, 0x7fffffffUL) == 0)
		;
}
#define wait_for_completion_interruptible(c)		({ wait_for_completion(c); 0; })
#define wait_for_completion_interruptible_timeout(c, t)	((long)wait_for_completion_timeout(c, t))
#define wait_for_completion_killable_timeout(c, t)	((long)wait_for_completion_timeout(c, t))
#define try_wait_for_completion(c)			({ bool d_ = (c)->done != 0; if (d_ && (c)->done != ~0u) (c)->done--; d_; })

#endif
