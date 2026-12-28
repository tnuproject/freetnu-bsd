/* Public domain. */

#ifndef _LINUX_DELAY_H
#define _LINUX_DELAY_H

#include <sys/param.h>
#include <sys/systm.h>

static inline void
udelay(unsigned long usecs)
{
	DELAY(usecs);
}

static inline void
ndelay(unsigned long nsecs)
{
	DELAY(MAX(nsecs / 1000, 1));
}

#ifdef __FreeTNU__
void freetnu_usleep(unsigned long, unsigned long);
void freetnu_msleep(unsigned long);
#endif
static inline void
usleep_range(unsigned long min, unsigned long max)
{
#ifdef __FreeTNU__
	/* interrupts are off while the kernel runs: DELAY keeps them out */
	freetnu_usleep(min, max);
#else
	DELAY((min + max) / 2);
#endif
}

/* XXX assumes state is TASK_UNINTERRUPTIBLE */
static inline void
usleep_range_state(unsigned long min, unsigned long max, unsigned int state)
{
	usleep_range(min, max);
}

static inline void
mdelay(unsigned long msecs)
{
	int loops = msecs;
	while (loops--)
		DELAY(1000);
}

#ifdef __FreeTNU__
/* a panel's 200 ms: others run meanwhile */
#define drm_msleep(x)		freetnu_msleep(x)
#else
#define drm_msleep(x)		mdelay(x)
#endif

static inline void
fsleep(unsigned long usecs)
{
#ifdef __FreeTNU__
	if (usecs > 10)
		freetnu_usleep(usecs, usecs * 2);
	else
#endif
	DELAY(usecs);
}

static inline unsigned int
msleep_interruptible(unsigned int msecs)
{
	int r = tsleep_nsec(&nowake, PWAIT|PCATCH, "msleepi",
	    MSEC_TO_NSEC(msecs));
	if (r == EINTR)
		return 1;
	return 0;
}

/* INT_MAX / 1000, delay() has an int microseconds arg */
#define MAX_UDELAY_MS 2147483

#endif
