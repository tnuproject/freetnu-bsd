/* Public domain. */

#ifndef _LINUX_EVENTFD_H
#define _LINUX_EVENTFD_H

#include <sys/types.h>
#include <linux/err.h>

struct eventfd_ctx;

extern struct eventfd_ctx *freetnu_gfx_eventfd_get(int);
extern void freetnu_gfx_eventfd_signal(struct eventfd_ctx *);
extern void freetnu_gfx_eventfd_put(struct eventfd_ctx *);

static inline struct eventfd_ctx *
eventfd_ctx_fdget(int fd)
{
	struct eventfd_ctx *c = freetnu_gfx_eventfd_get(fd);

	return c ? c : ERR_PTR(-EINVAL);
}

static inline void
eventfd_signal(struct eventfd_ctx *c)
{
	if (c)
		freetnu_gfx_eventfd_signal(c);
}

static inline void
eventfd_ctx_put(struct eventfd_ctx *c)
{
	if (c)
		freetnu_gfx_eventfd_put(c);
}

#endif
