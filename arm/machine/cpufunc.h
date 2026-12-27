/* What drivers and the glue ask of the processor directly: 64-bit ARM. */
#ifndef _MACHINE_CPUFUNC_H_
#define _MACHINE_CPUFUNC_H_

static __inline u_long
intr_disable(void)
{
	u_long daif;

	__asm volatile("mrs %0, daif; msr daifset, #2" : "=r" (daif) :: "memory");
	return (daif);
}
static __inline void
intr_restore(u_long daif)
{
	__asm volatile("msr daif, %0" :: "r" (daif) : "memory");
}
static __inline void
intr_enable(void)
{
	__asm volatile("msr daifclr, #2" ::: "memory");
}
/* the clock that programs can read too */
static __inline u_int64_t
rdtsc(void)
{
	u_int64_t t;

	__asm volatile("isb; mrs %0, cntvct_el0" : "=r" (t));
	return (t);
}
#define rdtsc_lfence()	rdtsc()
static __inline void
invlpg(u_int64_t addr)
{
	__asm volatile("dsb ishst; tlbi vaae1is, %0; dsb ish; isb" :: "r" (addr >> 12 & 0xfffffffffffUL) : "memory");
}
static __inline void
mfence(void)
{
	__asm volatile("dmb osh" ::: "memory");
}
static __inline void
breakpoint(void)
{
	__asm volatile("brk #0xf000");
}

#endif
