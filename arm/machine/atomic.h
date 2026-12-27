/*
 * Atomic operations for 64-bit ARM: the compiler's, with the interface of
 * OpenBSD's machine/atomic.h. (The compiler flags ask for no instructions
 * newer than ARMv8.0.)
 */
#ifndef _MACHINE_ATOMIC_H_
#define _MACHINE_ATOMIC_H_

#define __ATOMIC_CAS(name, type)					\
static inline type							\
name(volatile type *p, type e, type n)					\
{									\
	__atomic_compare_exchange_n(p, &e, n, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST); \
	return (e);							\
}
__ATOMIC_CAS(_atomic_cas_uint, unsigned int)
__ATOMIC_CAS(_atomic_cas_ulong, unsigned long)
#define atomic_cas_uint(_p, _e, _n)	_atomic_cas_uint((_p), (_e), (_n))
#define atomic_cas_ulong(_p, _e, _n)	_atomic_cas_ulong((_p), (_e), (_n))

static inline void *
_atomic_cas_ptr(volatile void *p, void *e, void *n)
{
	return ((void *)_atomic_cas_ulong((volatile unsigned long *)p, (unsigned long)e, (unsigned long)n));
}
#define atomic_cas_ptr(_p, _e, _n)	_atomic_cas_ptr((_p), (_e), (_n))

static inline unsigned int
_atomic_swap_uint(volatile unsigned int *p, unsigned int n) { return (__atomic_exchange_n(p, n, __ATOMIC_SEQ_CST)); }
static inline unsigned long
_atomic_swap_ulong(volatile unsigned long *p, unsigned long n) { return (__atomic_exchange_n(p, n, __ATOMIC_SEQ_CST)); }
static inline uint64_t
_atomic_swap_64(volatile uint64_t *p, uint64_t n) { return (__atomic_exchange_n(p, n, __ATOMIC_SEQ_CST)); }
static inline void *
_atomic_swap_ptr(volatile void *p, void *n) { return ((void *)_atomic_swap_ulong((volatile unsigned long *)p, (unsigned long)n)); }
#define atomic_swap_uint(_p, _n)	_atomic_swap_uint((_p), (_n))
#define atomic_swap_32(_p, _n)		_atomic_swap_uint((_p), (_n))
#define atomic_swap_ulong(_p, _n)	_atomic_swap_ulong((_p), (_n))
#define atomic_swap_64(_p, _n)		_atomic_swap_64((_p), (_n))
#define atomic_swap_ptr(_p, _n)		_atomic_swap_ptr((_p), (_n))

static inline unsigned int
_atomic_add_int_nv(volatile unsigned int *p, unsigned int v) { return (__atomic_add_fetch(p, v, __ATOMIC_SEQ_CST)); }
static inline unsigned long
_atomic_add_long_nv(volatile unsigned long *p, unsigned long v) { return (__atomic_add_fetch(p, v, __ATOMIC_SEQ_CST)); }
#define atomic_add_int_nv(_p, _v)	_atomic_add_int_nv((_p), (_v))
#define atomic_add_long_nv(_p, _v)	_atomic_add_long_nv((_p), (_v))
#define atomic_sub_int_nv(_p, _v)	_atomic_add_int_nv((_p), 0 - (_v))
#define atomic_sub_long_nv(_p, _v)	_atomic_add_long_nv((_p), 0 - (_v))
#define atomic_inc_int(_p)		((void)_atomic_add_int_nv((_p), 1))
#define atomic_dec_int(_p)		((void)_atomic_add_int_nv((_p), -1))
#define atomic_inc_long(_p)		((void)_atomic_add_long_nv((_p), 1))
#define atomic_dec_long(_p)		((void)_atomic_add_long_nv((_p), -1))
#define atomic_add_int(_p, _v)		((void)_atomic_add_int_nv((_p), (_v)))
#define atomic_sub_int(_p, _v)		((void)_atomic_add_int_nv((_p), 0 - (_v)))
#define atomic_add_long(_p, _v)		((void)_atomic_add_long_nv((_p), (_v)))
#define atomic_sub_long(_p, _v)		((void)_atomic_add_long_nv((_p), 0 - (_v)))

/* (to the outer shareable domain: devices see the order too) */
#define __membar(_f)			do { __asm volatile("dmb " _f ::: "memory"); } while (0)
#define membar_enter()			__membar("osh")
#define membar_exit()			__membar("osh")
#define membar_producer()		__membar("oshst")
#define membar_consumer()		__membar("oshld")
#define membar_sync()			__membar("osh")
#define membar_enter_after_atomic()	__membar("osh")
#define membar_exit_before_atomic()	__membar("osh")
#define virtio_membar_producer()	__membar("oshst")
#define virtio_membar_consumer()	__membar("oshld")
#define virtio_membar_sync()		__membar("osh")

static __inline void
atomic_setbits_int(volatile unsigned int *p, unsigned int v) { __atomic_or_fetch(p, v, __ATOMIC_SEQ_CST); }
static __inline void
atomic_clearbits_int(volatile unsigned int *p, unsigned int v) { __atomic_and_fetch(p, ~v, __ATOMIC_SEQ_CST); }
#define atomic_setbits_int		atomic_setbits_int
#define atomic_clearbits_int		atomic_clearbits_int

#endif /* _MACHINE_ATOMIC_H_ */
