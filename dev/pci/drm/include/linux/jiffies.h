/* Public domain. */

#ifndef _LINUX_JIFFIES_H
#define _LINUX_JIFFIES_H

#include <sys/types.h>
#include <sys/param.h>
#include <sys/time.h>
#include <sys/limits.h>
#include <sys/kernel.h>

#include <linux/cache.h>

#ifdef __FreeTNU__
/*
 * Linux's clock in the graphics drivers counts milliseconds, whatever hz is:
 * with hz they waited 10 ms where they asked for one. It is read from the
 * clock itself, so a loop that waits for it without sleeping ends.
 */
uint64_t freetnu_uptime_us(void);

static inline unsigned long
freetnu_jiffies(void)
{
	return (freetnu_uptime_us() / 1000);
}
#define jiffies		freetnu_jiffies()
#define jiffies_64	jiffies
#undef HZ
#define HZ	1000
#else
extern volatile unsigned long jiffies;
#define jiffies_64 jiffies /* XXX */
#undef HZ
#define HZ	hz
#endif

#define MAX_JIFFY_OFFSET	((INT_MAX >> 1) - 1)

#define time_in_range(x, min, max) ((x) >= (min) && (x) <= (max))

static inline unsigned int
jiffies_to_msecs(const unsigned long x)
{
	return (((uint64_t)(x)) * 1000 / HZ);
}

static inline unsigned int
jiffies_to_usecs(const unsigned long x)
{
	return (((uint64_t)(x)) * 1000000 / HZ);
}

static inline uint64_t
jiffies_to_nsecs(const unsigned long x)
{
#ifdef __FreeTNU__
	if ((uint64_t)(x) >= UINT64_MAX / 1000000ULL)
		return UINT64_MAX;
	return ((uint64_t)(x) * 1000000ULL);
#else
	return (((uint64_t)(x)) * 1000000000 / HZ);
#endif
}

#define secs_to_jiffies(x)	(((uint64_t)(x)) * HZ)
#define msecs_to_jiffies(x)	(((uint64_t)(x)) * HZ / 1000)
#ifdef __FreeTNU__
#define usecs_to_jiffies(x)	howmany((uint64_t)(x) * HZ, 1000000)
#define nsecs_to_jiffies(x)	(((uint64_t)(x)) / 1000000ULL)
#define nsecs_to_jiffies64(x)	(((uint64_t)(x)) / 1000000ULL)
#else
#define usecs_to_jiffies(x)	(((uint64_t)(x)) * HZ / 1000000)
#define nsecs_to_jiffies(x)	(((uint64_t)(x)) * HZ / 1000000000)
#define nsecs_to_jiffies64(x)	(((uint64_t)(x)) * HZ / 1000000000)
#endif

static inline uint64_t
get_jiffies_64(void)
{
	return jiffies;
}

static inline int
time_after(const unsigned long a, const unsigned long b)
{
	return((long)(b - a) < 0);
}
#define time_before(a,b)	time_after(b,a)

static inline int
time_after_eq(const unsigned long a, const unsigned long b)
{
	return((long)(b - a) <= 0);
}

static inline int
time_after_eq64(const unsigned long long a, const unsigned long long b)
{
	return((long long)(b - a) <= 0);
}

#define time_after32(a,b)	((int32_t)((uint32_t)(b) - (uint32_t)(a)) < 0)

#endif
