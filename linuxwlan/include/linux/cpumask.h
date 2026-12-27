/* (see percpu.h; where an interrupt goes is the kernel's business) */
#ifndef _LX_LINUX_CPUMASK_H
#define _LX_LINUX_CPUMASK_H
#include_next <linux/cpumask.h>
typedef struct cpumask { unsigned long bits[1]; } cpumask_t;
#undef num_online_cpus
#undef num_present_cpus
#undef for_each_possible_cpu
#define num_online_cpus()	1
#define num_present_cpus()	1
#define for_each_possible_cpu(i) for ((i) = 0; (i) < 1; (i)++)
#define cpu_online_mask		((const struct cpumask *)NULL)
#define cpumask_next(i, m)	0
#define cpumask_set_cpu(i, m)	((void)(i), (void)(m))
#endif
