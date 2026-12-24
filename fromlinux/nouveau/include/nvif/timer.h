/*
 * FreeTNU: waiting for the GPU by the GPU's own clock
 * Written from how nouveau uses it. BSD 2-Clause license, see LICENSE.
 */
#ifndef _FREETNU_NOUVEAU_INCLUDE_NVIF_TIMER_H
#define _FREETNU_NOUVEAU_INCLUDE_NVIF_TIMER_H
#include <nvif/os.h>

struct nvif_device;

struct nvif_timer_wait {
	struct nvif_device *device;
	u64 limit;		/* nanoseconds */
	u64 time0;		/* the first and the last reading */
	u64 time1;
	int reads;		/* of the same time: the clock stands still */
};

void nvif_timer_wait_init(struct nvif_device *, u64 nsec, struct nvif_timer_wait *);
s64 nvif_timer_wait_test(struct nvif_timer_wait *);

/* Run the statements again and again until they `break`: the nanoseconds that
 * took, or -ETIMEDOUT. */
#define nvif_nsec(d, n, code...) ({					\
	struct nvif_timer_wait _wait;					\
	s64 _taken = 0;							\
	nvif_timer_wait_init((d), (n), &_wait);				\
	do {								\
		code							\
	} while ((_taken = nvif_timer_wait_test(&_wait)) >= 0);		\
	_taken;								\
})
#define nvif_usec(d, u, code...)	nvif_nsec((d), (u) * 1000, ##code)
#define nvif_msec(d, m, code...)	nvif_usec((d), (m) * 1000, ##code)
#endif
