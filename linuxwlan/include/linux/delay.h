#ifndef _LINUX_DELAY_H
#define _LINUX_DELAY_H

#include <sys/param.h>
#include <sys/systm.h>
#include <linux/types.h>

/* A wait of a millisecond or more lets others run, where that is allowed (core/kpi.c). */
void	lx_usleep(unsigned long);
void	lx_mdelay(unsigned long);
static inline void udelay(unsigned long us) { delay(us); }
static inline void ndelay(unsigned long ns) { delay(max(1, ns / 1000)); }
static inline void mdelay(unsigned long ms) { lx_mdelay(ms); }
static inline void usleep_range(unsigned long a, unsigned long b) { lx_usleep(a); }
static inline void fsleep(unsigned long us) { lx_usleep(us); }
static inline unsigned long msleep_interruptible(unsigned int ms) { lx_usleep(ms * 1000UL); return (0); }
static inline void ssleep(unsigned int s) { lx_usleep(s * 1000000UL); }
/* (msleep: OpenBSD has another function of that name) */
#define drm_msleep(ms)	lx_usleep((ms) * 1000UL)

#endif
