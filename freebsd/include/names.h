/* FreeBSD's names for what fb.h has. Read last. */
#ifndef _FB_NAMES_H_
#define _FB_NAMES_H_

#define __FreeBSD_version	1500000

/* ---- the language ---- */
#undef bool
#undef true
#undef false
#define bool		_Bool
#define true		1
#define false		0
#undef KASSERT
#define KASSERT(e, m)	do { } while (0)
#define MPASS(e)	do { } while (0)
#undef CTASSERT
#define CTASSERT(e)	_Static_assert(e, #e)
#define __FBSDID(x)	struct fb_nothing
#define __DECONST(t, v)	((t)(uintptr_t)(const void *)(v))
#define __DEVOLATILE(t, v) ((t)(uintptr_t)(volatile void *)(v))
#define __containerof(p, t, m) ((t *)((char *)(p) - offsetof(t, m)))
#define __printflike(a, b)
#define __read_mostly
#define __read_frequently
#define __exclusive_cache_line
#define __diagused	__unused
#define __result_use_check
#ifndef __XSTRING
#define __XSTRING(x)	__STRING(x)
#endif
#undef CACHE_LINE_SIZE
#define CACHE_LINE_SIZE	64
#undef roundup2
#undef rounddown2
#undef rounddown
#define roundup2(x, y)	(((x) + ((y) - 1)) & ~((y) - 1))
#define rounddown2(x, y) ((x) & ~((y) - 1))
#define rounddown(x, y)	(((x) / (y)) * (y))
#undef powerof2
#define powerof2(x)	((((x) - 1) & (x)) == 0)
#undef howmany
#define howmany(x, y)	(((x) + ((y) - 1)) / (y))
#undef fls
#undef flsl
#undef ffsl
#undef ffsll
#define fls(x)		((x) == 0 ? 0 : 32 - __builtin_clz((unsigned int)(x)))
#define flsl(x)		((x) == 0 ? 0 : 64 - __builtin_clzl((unsigned long)(x)))
#define flsll(x)	flsl(x)
#define ffsl(x)		__builtin_ffsl(x)
#define ffsll(x)	__builtin_ffsll(x)
#undef ilog2
#define ilog2(x)	(flsl(x) - 1)
#define bitcount32(x)	__builtin_popcount(x)
#define bitcount64(x)	__builtin_popcountll(x)
#undef bitcount16
#define bitcount16(x)	__builtin_popcount((uint16_t)(x))
#define imin(a, b)	((int)(a) < (int)(b) ? (int)(a) : (int)(b))
#define imax(a, b)	((int)(a) > (int)(b) ? (int)(a) : (int)(b))
#undef ulmin
#define ulmin(a, b)	((u_long)(a) < (u_long)(b) ? (u_long)(a) : (u_long)(b))
#define uqmin(a, b)	ulmin(a, b)
#define cpu_spinwait()	__builtin_ia32_pause()
#undef mb
#undef rmb
#undef wmb
#define mb()		__asm volatile("mfence" ::: "memory")
#define rmb()		__asm volatile("lfence" ::: "memory")
#define wmb()		__asm volatile("sfence" ::: "memory")
#undef __compiler_membar
#define __compiler_membar() __asm volatile("" ::: "memory")
#define prefetch(x)	__builtin_prefetch(x)
typedef unsigned int	fb_uint;
#undef __noinline
#define __noinline	__attribute__((__noinline__))
#define __always_inline __attribute__((__always_inline__))
#undef bswap16
#undef bswap32
#undef bswap64
#define bswap16(x)	__builtin_bswap16(x)
#define bswap32(x)	__builtin_bswap32(x)
#define bswap64(x)	__builtin_bswap64(x)
typedef vaddr_t		vm_offset_t;
typedef paddr_t		vm_paddr_t;
typedef void		*z_streamp;		/* (bxe keeps a pointer to one, and never unpacks anything) */
#define boolean_t	int
#ifndef TRUE
#define TRUE		1
#define FALSE		0
#endif
#define __FreeBSD__	15
#define panic(...)	panic(__VA_ARGS__)
#define bootverbose	0
#define mp_ncpus	1
#undef mp_maxid
#define mp_maxid	0
#undef curcpu
#define curcpu		0
#undef PCPU_GET
#define PCPU_GET(x)	0
#undef CPU_FOREACH
#define CPU_FOREACH(i)	for ((i) = 0; (i) < 1; (i)++)
#define curthread	curproc
#define td_tid		p_tid
#define priv_check(t, p) 0
#define PRIV_DRIVER	0
#define critical_enter() do { } while (0)
#define critical_exit()	do { } while (0)
#define sched_bind(t, c) do { } while (0)
#define sched_unbind(t)	do { } while (0)
#define maybe_yield()	do { } while (0)
#define kdb_backtrace()	do { } while (0)
#define KDB_STACK_DUMP	0
#define vm_guest	0
#define CTR0(...)	do { } while (0)
#define CTR1(...)	do { } while (0)
#define CTR2(...)	do { } while (0)
#define CTR3(...)	do { } while (0)
#define CTR4(...)	do { } while (0)
#define CTR5(...)	do { } while (0)
#define CTR6(...)	do { } while (0)
#define SDT_PROVIDER_DEFINE(...)
#define SDT_PROBE_DEFINE1(...)

/* bits in many words */
#define bitstr_t	unsigned long
#define bitstr_size(n)	(howmany(n, 64) * 8)
#define bit_decl(n, b)	unsigned long n[howmany(b, 64)]
#undef setbit
#undef clrbit
#undef isset
#undef isclr
#define setbit(a, i)	(((unsigned char *)(a))[(i) / 8] |= 1 << (i) % 8)
#define clrbit(a, i)	(((unsigned char *)(a))[(i) / 8] &= ~(1 << (i) % 8))
#define isset(a, i)	(((const unsigned char *)(a))[(i) / 8] & 1 << (i) % 8)
#define isclr(a, i)	(!isset(a, i))
#define bit_set(a, i)	((a)[(i) / 64] |= 1UL << (i) % 64)
#define bit_clear(a, i)	((a)[(i) / 64] &= ~(1UL << (i) % 64))
#define bit_test(a, i)	(((a)[(i) / 64] >> (i) % 64 & 1) != 0)
typedef struct { unsigned long b[1]; } fb_cpuset;
#define cpuset_t	fb_cpuset
#define CPU_ZERO(s)	((s)->b[0] = 0)
#define CPU_SET(i, s)	((s)->b[0] |= 1UL << (i))
#define CPU_SETOF(i, s)	((s)->b[0] = 1UL << (i))
#define CPU_ISSET(i, s)	((s)->b[0] >> (i) & 1)
#define CPU_FFS(s)	__builtin_ffsl((s)->b[0])

/* one after another, whoever does it */
#undef atomic_add_int
#undef atomic_sub_int
#undef atomic_cas_uint
#undef atomic_add_long
#undef atomic_sub_long
#define FB_ADD(p, v)	((void)__atomic_fetch_add(p, v, __ATOMIC_SEQ_CST))
#define FB_SUB(p, v)	((void)__atomic_fetch_sub(p, v, __ATOMIC_SEQ_CST))
#define FB_OR(p, v)	((void)__atomic_fetch_or(p, v, __ATOMIC_SEQ_CST))
#define FB_AND(p, v)	((void)__atomic_fetch_and(p, v, __ATOMIC_SEQ_CST))
#define FB_GET(p)	__atomic_load_n(p, __ATOMIC_SEQ_CST)
#define FB_PUT(p, v)	__atomic_store_n(p, v, __ATOMIC_SEQ_CST)
#define FB_CAS(p, o, n)	({ __typeof__(__atomic_load_n(p, __ATOMIC_RELAXED)) _o = (__typeof__(_o))(o); __atomic_compare_exchange_n(p, &_o, n, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST); })
#define atomic_add_int(p, v)	FB_ADD(p, v)
#define atomic_add_32(p, v)	FB_ADD(p, v)
#define atomic_add_64(p, v)	FB_ADD(p, v)
#define atomic_add_long(p, v)	FB_ADD(p, v)
#define atomic_add_acq_int(p, v) FB_ADD(p, v)
#define atomic_add_rel_int(p, v) FB_ADD(p, v)
#define atomic_add_acq_long(p, v) FB_ADD(p, v)
#define atomic_add_rel_long(p, v) FB_ADD(p, v)
#define atomic_subtract_int(p, v) FB_SUB(p, v)
#define atomic_subtract_acq_int(p, v) FB_SUB(p, v)
#define atomic_subtract_rel_int(p, v) FB_SUB(p, v)
#define atomic_subtract_long(p, v) FB_SUB(p, v)
#define atomic_subtract_acq_long(p, v) FB_SUB(p, v)
#define atomic_subtract_32(p, v) FB_SUB(p, v)
#define atomic_subtract_64(p, v) FB_SUB(p, v)
#define atomic_set_int(p, v)	FB_OR(p, v)
#define atomic_set_32(p, v)	FB_OR(p, v)
#define atomic_set_acq_int(p, v) FB_OR(p, v)
#define atomic_set_rel_int(p, v) FB_OR(p, v)
#define atomic_set_long(p, v)	FB_OR(p, v)
#define atomic_set_acq_long(p, v) FB_OR(p, v)
#define atomic_clear_int(p, v)	FB_AND(p, ~(v))
#define atomic_clear_32(p, v)	FB_AND(p, ~(v))
#define atomic_clear_acq_int(p, v) FB_AND(p, ~(v))
#define atomic_clear_rel_int(p, v) FB_AND(p, ~(v))
#define atomic_clear_long(p, v)	FB_AND(p, ~(v))
#define atomic_clear_acq_long(p, v) FB_AND(p, ~(v))
#define atomic_load_int(p)	FB_GET(p)
#define atomic_load_32(p)	FB_GET(p)
#define atomic_load_64(p)	FB_GET(p)
#define atomic_load_ptr(p)	FB_GET(p)
#define atomic_load_long(p)	FB_GET(p)
#define atomic_load_acq_int(p)	FB_GET(p)
#define atomic_load_acq_32(p)	FB_GET(p)
#define atomic_load_acq_64(p)	FB_GET(p)
#define atomic_load_acq_long(p)	FB_GET(p)
#define atomic_load_acq_ptr(p)	FB_GET(p)
#define atomic_store_int(p, v)	FB_PUT(p, v)
#define atomic_store_32(p, v)	FB_PUT(p, v)
#define atomic_store_rel_int(p, v) FB_PUT(p, v)
#define atomic_store_rel_32(p, v) FB_PUT(p, v)
#define atomic_store_rel_64(p, v) FB_PUT(p, v)
#define atomic_store_rel_long(p, v) FB_PUT(p, v)
#define atomic_store_rel_ptr(p, v) FB_PUT(p, v)
#define atomic_cmpset_int(p, o, n) FB_CAS(p, o, n)
#define atomic_cmpset_32(p, o, n) FB_CAS(p, o, n)
#define atomic_cmpset_64(p, o, n) FB_CAS(p, o, n)
#define atomic_cmpset_acq_int(p, o, n) FB_CAS(p, o, n)
#define atomic_cmpset_rel_int(p, o, n) FB_CAS(p, o, n)
#define atomic_cmpset_long(p, o, n) FB_CAS(p, o, n)
#define atomic_cmpset_acq_long(p, o, n) FB_CAS(p, o, n)
#define atomic_cmpset_ptr(p, o, n) FB_CAS(p, o, n)
#define atomic_fetchadd_int(p, v) __atomic_fetch_add(p, v, __ATOMIC_SEQ_CST)
#define atomic_fetchadd_32(p, v) __atomic_fetch_add(p, v, __ATOMIC_SEQ_CST)
#define atomic_fetchadd_64(p, v) __atomic_fetch_add(p, v, __ATOMIC_SEQ_CST)
#define atomic_fetchadd_long(p, v) __atomic_fetch_add(p, v, __ATOMIC_SEQ_CST)
#undef atomic_swap_int
#define atomic_swap_int(p, v)	__atomic_exchange_n(p, v, __ATOMIC_SEQ_CST)
#define atomic_swap_ptr(p, v)	__atomic_exchange_n(p, v, __ATOMIC_SEQ_CST)
#define atomic_readandclear_int(p) __atomic_exchange_n(p, 0, __ATOMIC_SEQ_CST)
#define atomic_readandclear_32(p) __atomic_exchange_n(p, 0, __ATOMIC_SEQ_CST)
#define atomic_readandclear_long(p) __atomic_exchange_n(p, 0, __ATOMIC_SEQ_CST)
#define atomic_thread_fence_acq() __compiler_membar()
#define atomic_thread_fence_rel() __compiler_membar()
#define atomic_thread_fence_seq_cst() mb()

/* ---- memory ---- */
#undef MALLOC_DECLARE
#undef MALLOC_DEFINE
#define MALLOC_DECLARE(t)
#define MALLOC_DEFINE(t, a, b)	struct fb_nothing
#define malloc(n, t, f)		fb_malloc(n, f)
#define malloc_domainset(n, t, d, f) fb_malloc(n, f)
#define mallocarray(n, z, t, f)	fb_malloc((size_t)(n) * (z), f)
#define realloc(p, n, t, f)	fb_realloc(p, n, f)
#define free(p, t)		fb_free(p)
#define zfree(p, t)		fb_free(p)
#define contigmalloc(n, t, f, lo, hi, a, b) fb_contigmalloc(n, f, lo, hi, a, b)
#define contigfree(p, n, t)	fb_contigfree(p, n)
#define kmem_alloc_contig(n, f, lo, hi, a, b, attr) fb_contigmalloc(n, f, lo, hi, a, b)
#define kmem_free(p, n)		fb_contigfree(p, n)
#define VM_MEMATTR_DEFAULT	0
#define VM_MEMATTR_UNCACHEABLE	1
#undef vtophys
#define vtophys(p)		fb_vtophys((const void *)(uintptr_t)(p))
#define pmap_kextract(p)	fb_vtophys((const void *)(uintptr_t)(p))
#undef copyin
#undef copyout
#define copyin(a, b, n)		EFAULT
#define copyout(a, b, n)	EFAULT
#ifndef bcopy
#define bcopy(a, b, n)		memmove(b, a, n)
#endif

/* ---- locks ---- */
#define mtx			fb_lk
#define sx			fb_lk
#define MTX_DEF			0
#define MTX_SPIN		FB_SPIN
#define MTX_RECURSE		FB_RECURSE
#define MTX_DUPOK		0
#define MTX_NEW			0
#define MTX_NETWORK_LOCK	"net"
#undef mtx_init
#define mtx_init(m, n, t, k)	fb_lock_init(m, n, k)
#define mtx_destroy(m)		fb_lock_destroy(m)
#define mtx_lock(m)		fb_lock(m)
#define mtx_unlock(m)		fb_unlock(m)
#define mtx_trylock(m)		fb_trylock(m)
#define mtx_lock_spin(m)	fb_lock(m)
#define mtx_unlock_spin(m)	fb_unlock(m)
#define mtx_owned(m)		fb_owned(m)
#undef mtx_initialized
#define mtx_initialized(m)	((m)->ready)
#undef mtx_assert
#define mtx_assert(m, w)	do { } while (0)
#define MA_OWNED		1
#define MA_NOTOWNED		2
#define mtx_sleep(c, m, p, w, t) fb_sleep(c, m, w, t)
#undef msleep
#define msleep(c, m, p, w, t)	fb_sleep(c, m, w, t)
#undef tsleep
#define tsleep(c, p, w, t)	fb_sleep(c, NULL, w, t)
#define msleep_spin(c, m, w, t)	fb_sleep(c, m, w, t)
#undef wakeup_one
#define wakeup_one(c)		wakeup(c)
#define sx_init(m, n)		fb_lock_init(m, n, 0)
#define sx_init_flags(m, n, f)	fb_lock_init(m, n, 0)
#define sx_destroy(m)		fb_lock_destroy(m)
#define sx_xlock(m)		fb_lock(m)
#define sx_xunlock(m)		fb_unlock(m)
#define sx_slock(m)		fb_slock(m)
#define sx_sunlock(m)		fb_sunlock(m)
#define sx_unlock(m)		fb_anyunlock(m)
#define sx_try_xlock(m)		fb_trylock(m)
#define sx_xlocked(m)		fb_owned(m)
#define sx_xlock_sig(m)		(fb_lock(m), 0)
#define sx_slock_sig(m)		(fb_lock(m), 0)
#define sx_sleep(c, m, p, w, t)	fb_sleep(c, m, w, t)
#define sx_assert(m, w)		do { } while (0)
#define SX_RECURSE		0
#define SX_DUPOK		0
#define SX_NOWITNESS		0
#define SA_LOCKED		0
#define SA_XLOCKED		0
#define SA_UNLOCKED		0
#define MTX_SYSINIT(n, m, d, k)	static void fb_mtx_##n(void *a) { mtx_init(m, d, NULL, k); } const struct fb_init fb_init_##n = { NULL, fb_mtx_##n, NULL, 0 }
#define SX_SYSINIT(n, m, d)	static void fb_sx_##n(void *a) { sx_init(m, d); } const struct fb_init fb_init_##n = { NULL, fb_sx_##n, NULL, 0 }
#define rwlock_fb		fb_lk
#undef DELAY
#define DELAY(us)		fb_delay(us)
#define pause(w, t)		fb_sleep(&fb_pausing, NULL, w, t)
#define pause_sbt(w, t, p, f)	fb_delay((int)((t) >> 12) * 244 / 1000 + 1)
static __unused int fb_pausing;

/* ---- time ---- */
typedef int64_t			fb_sbt;
#define sbintime_t		fb_sbt
#define SBT_1S			((fb_sbt)1 << 32)
#define SBT_1M			(SBT_1S * 60)
#define SBT_1MS			(SBT_1S / 1000)
#define SBT_1US			(SBT_1S / 1000000)
#define SBT_1NS			(SBT_1S / 1000000000)
#define SBT_MAX			0x7fffffffffffffffLL
#define sbinuptime()		((fb_sbt)fb_uptime_sbt())
#define getsbinuptime()		((fb_sbt)fb_uptime_sbt())
#define sbttons(t)		((((t) >> 32) * 1000000000) + ((((t) & 0xffffffff) * 1000000000) >> 32))
#define sbttous(t)		((((t) >> 32) * 1000000) + ((((t) & 0xffffffff) * 1000000) >> 32))
#define sbttoms(t)		((((t) >> 32) * 1000) + ((((t) & 0xffffffff) * 1000) >> 32))
#define mstosbt(t)		((fb_sbt)(t) * SBT_1MS)
#define ustosbt(t)		((fb_sbt)(t) * SBT_1US)
#define nstosbt(t)		((fb_sbt)(t) * SBT_1NS)
#undef time_uptime
#define time_uptime		((time_t)(fb_uptime_sbt() >> 32))
#define C_HARDCLOCK		0
#define C_PREL(x)		0
#define C_ABSOLUTE		0
#define C_CATCH			0

/* ---- timers and queues of tasks ---- */
#define callout			fb_callout
#define callout_init(c, s)	fb_callout_init(c, NULL, 0)
#define callout_init_mtx(c, m, f) fb_callout_init(c, m, f)
#define callout_init_sx(c, m, f) fb_callout_init(c, m, f)
#define CALLOUT_RETURNUNLOCKED	1
#define callout_reset(c, t, f, a) fb_callout_reset(c, t, (void (*)(void *))(f), a)
#define callout_reset_on(c, t, f, a, u) fb_callout_reset(c, t, (void (*)(void *))(f), a)
#define callout_schedule(c, t)	fb_callout_reset(c, t, (c)->fn, (c)->arg)
#define callout_reset_sbt(c, s, p, f, a, g) fb_callout_reset(c, (int)(sbttoms(s) * hz / 1000) + 1, (void (*)(void *))(f), a)
#define callout_stop(c)		fb_callout_stop(c, 0)
#define callout_drain(c)	fb_callout_stop(c, 1)
#define callout_pending(c)	((c)->pending)
#define callout_active(c)	((c)->active)
#define callout_deactivate(c)	((c)->active = 0)
#define task			fb_task
#define task_fn_t		fb_task_fn
typedef void			fb_task_fn(void *, int);
#define taskqueue		fb_taskq
#define timeout_task		fb_timeout_task
#undef TASK_INIT
#define TASK_INIT(t, p, f, a)	do { memset(t, 0, sizeof(*(t))); (t)->fn = (void (*)(void *, int))(f); (t)->ctx = (a); } while (0)
#define NET_TASK_INIT(t, p, f, a) TASK_INIT(t, p, f, a)
#define TIMEOUT_TASK_INIT(q, t, p, f, a) fb_timeout_task_init(q, t, f, a)
#define taskqueue_create(n, f, e, c) fb_taskq_create(n)
#define taskqueue_create_fast(n, f, e, c) fb_taskq_create(n)
#define taskqueue_thread_enqueue	NULL
#define taskqueue_start_threads(q, n, p, ...) fb_taskq_threads(q, n, __VA_ARGS__)
#define taskqueue_start_threads_cpuset(q, n, p, c, ...) fb_taskq_threads(q, n, __VA_ARGS__)
#define taskqueue_free(q)	fb_taskq_free(q)
#define taskqueue_enqueue(q, t)	fb_enqueue(q, t)
#define taskqueue_enqueue_timeout(q, t, n) fb_enqueue_timeout(q, t, n)
#define taskqueue_enqueue_timeout_sbt(q, t, s, p, f) fb_enqueue_timeout(q, t, (int)(sbttoms(s) * hz / 1000) + 1)
#define taskqueue_cancel(q, t, n) fb_cancel(q, t, n)
#define taskqueue_cancel_timeout(q, t, n) fb_cancel_timeout(q, t, n)
#define taskqueue_drain(q, t)	fb_drain(q, t)
#define taskqueue_drain_timeout(q, t) fb_drain_timeout(q, t)
#define taskqueue_drain_all(q)	fb_drain_all(q)
#define taskqueue_quiesce(q)	fb_drain_all(q)
#define taskqueue_block(q)	fb_taskq_block(q, 1)
#define taskqueue_unblock(q)	fb_taskq_block(q, 0)
#define taskqueue_member(q, t)	fb_taskq_member(q)
#define taskqueue_thread	fb_taskq_thread
#define taskqueue_fast		fb_taskq_thread
#define taskqueue_swi		fb_taskq_thread
#define PI_NET			0
#define PI_SOFT			0
#define PI_REALTIME		0
#undef PWAIT
#define PWAIT			0
#define PCATCH			0
#undef PZERO
#define PZERO			0

/* ---- memory for the card ---- */
#define bus_dma_tag_t		fb_dma_tag_t
#define bus_dmamap_t		fb_dma_map_t
#define bus_dmamap_callback_t	fb_dma_cb
#define bus_dmamap_callback2_t	fb_dma_cb2
#define bus_dma_lock_t		void
#define busdma_lock_mutex	NULL
#undef BUS_SPACE_MAXADDR
#undef BUS_SPACE_MAXADDR_32BIT
#undef BUS_SPACE_MAXSIZE
#define BUS_SPACE_MAXADDR	(~0ULL)
#define BUS_SPACE_MAXADDR_48BIT	0xffffffffffffULL
#define BUS_SPACE_MAXADDR_40BIT	0xffffffffffULL
#define BUS_SPACE_MAXADDR_36BIT	0xfffffffffULL
#define BUS_SPACE_MAXADDR_32BIT	0xffffffffULL
#define BUS_SPACE_MAXSIZE	0xffffffffULL
#define BUS_SPACE_MAXSIZE_32BIT	0xffffffffULL
#define BUS_SPACE_UNRESTRICTED	1024
#undef BUS_DMA_KEEP_PG_OFFSET
#define BUS_DMA_KEEP_PG_OFFSET	0
#undef bus_dmamap_create
#undef bus_dmamap_destroy
#undef bus_dmamap_load
#undef bus_dmamap_load_mbuf
#undef bus_dmamap_unload
#undef bus_dmamap_sync
#undef bus_dmamem_alloc
#undef bus_dmamem_free
#define bus_dma_tag_create(up, al, bo, lo, hi, ff, fa, ms, ns, mg, fl, lf, la, t) fb_dma_tag_create(up, al, bo, lo, ms, ns, mg, fl, t)
#define bus_dma_tag_destroy(t)	fb_dma_tag_destroy(t)
#define bus_dmamap_create(t, f, m) fb_dmamap_create(t, f, m)
#define bus_dmamap_destroy(t, m) fb_dmamap_destroy(t, m)
#define bus_dmamem_alloc(t, v, f, m) fb_dmamem_alloc(t, v, f, m)
#define bus_dmamem_free(t, v, m) fb_dmamem_free(t, v, m)
#define bus_dmamap_load(t, m, p, n, f, a, g) fb_dmamap_load(t, m, p, n, f, a, g)
#define bus_dmamap_load_mbuf(t, m, b, f, a, g) fb_dmamap_load_mbuf(t, m, b, f, a, g)
#define bus_dmamap_load_mbuf_sg(t, m, b, s, n, g) fb_dmamap_load_mbuf_sg(t, m, b, s, n, g)
#define bus_dmamap_unload(t, m)	fb_dmamap_unload(t, m)
#define bus_dmamap_sync(t, m, o) fb_dmamap_sync(t, m, o)
#define bus_get_dma_tag(d)	(&(d)->root)

/* ---- devices ---- */
#define device_t		fb_device_t
#define devclass_t		int
#define driver_t		struct fb_driver
#define device_method_t		struct fb_method
#define KOBJ_NAME(n)		#n
#define DEVMETHOD(n, f)		{ #n, (void *)(f) }
#define KOBJMETHOD(n, f)	{ #n, (void *)(f) }
#define DEVMETHOD_END		{ 0, 0 }
#define KOBJMETHOD_END		{ 0, 0 }
#define DRIVER_MODULE(n, b, d, e, a) const struct fb_module fb_module_##n##_##b = { #n, #b, &d, (fb_event *)(e) }
#define DRIVER_MODULE_ORDERED(n, b, d, e, a, o) DRIVER_MODULE(n, b, d, e, a)
#define DEFINE_CLASS_0(n, c, m, z) struct fb_driver c = { #n, m, z }
#define MODULE_DEPEND(...)	struct fb_nothing
#define MODULE_VERSION(...)	struct fb_nothing
/* (tools/mkwlan.py reads the table of cards where this points to) */
struct fb_pnp { const char *what; const void *table; unsigned long size, count; };
#define MODULE_PNP_INFO(w, b, n, t, c) const struct fb_pnp fb_pnp_##b##_##n = { w, t, sizeof((t)[0]), c }
#define module_t		void *
typedef struct { const char *name; int (*event)(void *, int, void *); void *arg; } moduledata_t;
#define DECLARE_MODULE(n, d, s, o) static int fb_event_##n(void *m, int e, void *a) { return ((*d.event)(m, e, d.arg)); } const struct fb_init fb_init_##n = { fb_event_##n, NULL, NULL, 0 }
#define SI_SUB_LOCK		0
#define SI_SUB_DRIVERS		0
#define SI_SUB_KICK_SCHEDULER	1
#define SYSINIT(n, s, o, f, a)	const struct fb_init fb_init_##n = { NULL, (void (*)(void *))(f), (void *)(a), s }
#define SYSUNINIT(...)		struct fb_nothing
#define MOD_LOAD		1
#define MOD_UNLOAD		2
#define BUS_PROBE_SPECIFIC	0
#define BUS_PROBE_VENDOR	(-10)
#define BUS_PROBE_DEFAULT	(-20)
#define BUS_PROBE_LOW_PRIORITY	(-40)
#define BUS_PROBE_GENERIC	(-100)
#define BUS_PROBE_NOWILDCARD	(-2000000000)
#define device_get_softc(d)	((d)->softc)
#define device_get_ivars(d)	((d)->ivars)
#define device_set_ivars(d, v)	((d)->ivars = (v))
#define device_get_unit(d)	((d)->unit)
#define device_get_name(d)	((d)->mod != NULL ? (d)->mod->driver->name : "fb")
#define device_get_nameunit(d)	((const char *)(d)->name)
#define device_get_desc(d)	((const char *)(d)->desc)
#define device_get_parent(d)	((d)->parent != NULL ? (d)->parent : (d))
#define device_get_children(d, l, n) fb_get_children(d, l, n)
#define device_is_attached(d)	((d)->attached)
#define device_get_state(d)	((d)->attached ? DS_ATTACHED : DS_ALIVE)
#define DS_ALIVE		20
#define DS_ATTACHING		25
#define DS_ATTACHED		30
#define device_set_desc(d, s)	fb_set_desc(d, "%s", s)
#define device_set_desc_copy(d, s) fb_set_desc(d, "%s", s)
#define device_set_descf(d, ...) fb_set_desc(d, __VA_ARGS__)
#define device_printf(d, ...)	fb_printf(d, __VA_ARGS__)
#define device_add_child(d, n, u) fb_add_child(d, n, u)
#define DEVICE_UNIT_ANY		(-1)
#define device_delete_child(d, c) fb_delete_child(d, c)
#define device_quiet(d)		do { } while (0)
#define device_busy(d)		do { } while (0)
#define device_unbusy(d)	do { } while (0)
#define device_verbose(d)	do { } while (0)
#define bus_generic_probe	NULL
#define bus_generic_attach(d)	fb_attach_children(d)
#define bus_attach_children(d)	fb_attach_children(d)
#define bus_generic_detach(d)	fb_detach_children(d)
#define bus_detach_children(d)	fb_detach_children(d)
#define bus_generic_print_child	NULL
#define bus_generic_driver_added NULL
#define bus_topo_lock()		do { } while (0)
#define bus_topo_unlock()	do { } while (0)
#define device_get_sysctl_ctx(d) ((struct sysctl_ctx_list *)NULL)
#define device_get_sysctl_tree(d) (&fb_oid)
#define resource		fb_res
#define SYS_RES_IRQ		1
#define SYS_RES_MEMORY		3
#define SYS_RES_IOPORT		4
#define RF_ACTIVE		2
#define RF_SHAREABLE		4
#define RF_PREFETCHABLE		0x100
#define RF_OPTIONAL		0
#define bus_alloc_resource_any(d, t, r, f) fb_alloc_res(d, t, r, 0, ~0UL, 1, f)
#define bus_alloc_resource(d, t, r, s, e, c, f) fb_alloc_res(d, t, r, s, e, c, f)
#define bus_release_resource(d, t, r, p) fb_release_res(d, t, r, p)
#define bus_activate_resource(d, t, r, p) 0
#define bus_deactivate_resource(d, t, r, p) 0
#define rman_get_bustag(r)	((r)->t)
#define rman_get_bushandle(r)	((r)->h)
#define rman_get_start(r)	((r)->start)
#define rman_get_end(r)		((r)->start + (r)->size - 1)
#define rman_get_size(r)	((r)->size)
#define rman_get_rid(r)		((r)->rid)
#define rman_get_virtual(r)	((void *)(r)->at)
#define rman_get_flags(r)	0
#define driver_filter_t		fb_filter
#define driver_intr_t		fb_intr
typedef int			fb_filter(void *);
typedef void			fb_intr(void *);
#define FILTER_STRAY		1
#define FILTER_HANDLED		2
#define FILTER_SCHEDULE_THREAD	4
#define INTR_TYPE_NET		4
#define INTR_TYPE_MISC		16
#define INTR_MPSAFE		0x200
#define INTR_EXCL		0x100
#define bus_setup_intr(d, r, g, f, h, a, c) fb_setup_intr(d, r, g, (int (*)(void *))(f), (void (*)(void *))(h), a, c)
#define bus_teardown_intr(d, r, c) fb_teardown_intr(d, r, c)
#define bus_describe_intr(...)	0
#define bus_bind_intr(...)	0
#define bus_get_cpus(...)	ENXIO
#define bus_read_1(r, o)	bus_space_read_1((r)->t, (r)->h, o)
#define bus_read_2(r, o)	bus_space_read_2((r)->t, (r)->h, o)
#define bus_read_4(r, o)	bus_space_read_4((r)->t, (r)->h, o)
#define bus_read_8(r, o)	bus_space_read_8((r)->t, (r)->h, o)
#define bus_write_1(r, o, v)	bus_space_write_1((r)->t, (r)->h, o, v)
#define bus_write_2(r, o, v)	bus_space_write_2((r)->t, (r)->h, o, v)
#define bus_write_4(r, o, v)	bus_space_write_4((r)->t, (r)->h, o, v)
#define bus_write_8(r, o, v)	bus_space_write_8((r)->t, (r)->h, o, v)
#define bus_barrier(r, o, n, f)	bus_space_barrier((r)->t, (r)->h, o, n, f)
#define bus_space_read_stream_4	bus_space_read_4
#define bus_space_write_stream_4 bus_space_write_4

/* ---- PCI ---- */
#define pci_get_vendor(d)	((uint16_t)fb_pci_read(d, 0x00, 2))
#define pci_get_device(d)	((uint16_t)fb_pci_read(d, 0x02, 2))
#define pci_get_devid(d)	fb_pci_read(d, 0x00, 4)
#define pci_get_revid(d)	((uint8_t)fb_pci_read(d, 0x08, 1))
#define pci_get_progif(d)	((uint8_t)fb_pci_read(d, 0x09, 1))
#define pci_get_subclass(d)	((uint8_t)fb_pci_read(d, 0x0a, 1))
#define pci_get_class(d)	((uint8_t)fb_pci_read(d, 0x0b, 1))
#define pci_get_subvendor(d)	((uint16_t)fb_pci_read(d, 0x2c, 2))
#define pci_get_subdevice(d)	((uint16_t)fb_pci_read(d, 0x2e, 2))
#define pci_get_irq(d)		((uint8_t)fb_pci_read(d, 0x3c, 1))
#define pci_get_domain(d)	0
#define pci_get_bus(d)		fb_pci_where(d, 0)
#define pci_get_slot(d)		fb_pci_where(d, 1)
#define pci_get_function(d)	fb_pci_where(d, 2)
#define pci_get_rid(d)		(pci_get_bus(d) << 8 | pci_get_slot(d) << 3 | pci_get_function(d))
#define pci_read_config(d, r, w) fb_pci_read(d, r, w)
#define pci_write_config(d, r, v, w) fb_pci_write(d, r, v, w)
#define pci_find_cap(d, c, p)	fb_pci_cap(d, c, p)
#define pci_find_extcap(d, c, p) fb_pci_extcap(d, c, p)
#define pci_enable_busmaster(d)	(fb_pci_write(d, 4, fb_pci_read(d, 4, 2) | 4, 2), 0)
#define pci_disable_busmaster(d) (fb_pci_write(d, 4, fb_pci_read(d, 4, 2) & ~4, 2), 0)
#define pci_enable_io(d, t)	(fb_pci_write(d, 4, fb_pci_read(d, 4, 2) | ((t) == SYS_RES_IOPORT ? 1 : 2), 2), 0)
#define pci_msi_count(d)	fb_pci_vectors(d, 0)
#define pci_msix_count(d)	fb_pci_vectors(d, 1)
#define pci_alloc_msi(d, n)	fb_pci_alloc(d, 0, n)
#define pci_alloc_msix(d, n)	fb_pci_alloc(d, 1, n)
#define pci_release_msi(d)	fb_pci_release(d)
#define pci_msix_table_bar(d)	fb_pci_msix_bar(d, 0)
#define pci_msix_pba_bar(d)	fb_pci_msix_bar(d, 1)
#define pci_save_state(d)	fb_pci_save(d, 0)
#define pci_restore_state(d)	fb_pci_save(d, 1)
#define pci_get_powerstate(d)	0
#undef pci_set_powerstate
#define pci_set_powerstate(d, s) 0
#define PCI_POWERSTATE_D0	0
#define PCI_POWERSTATE_D3	3
#define pci_get_vpd_ident(d, p)	ENXIO
#define pci_get_vpd_readonly(d, k, p) ENXIO
#define pci_iov_detach(d)	0
#define pcie_flr(d, us, f)	(fb_pci_flr(d) == 0)
#define pcie_get_max_completion_timeout(d) 50000
static __inline int fb_expcap(fb_device_t d) { int c = 0; fb_pci_cap(d, 0x10, &c); return (c); }
static __inline int fb_readrq(fb_device_t d) { int c = fb_expcap(d); return (c ? 128 << (fb_pci_read(d, c + 8, 2) >> 12 & 7) : 0); }
static __inline int fb_set_readrq(fb_device_t d, int n) { int c = fb_expcap(d); if (c) fb_pci_write(d, c + 8, (fb_pci_read(d, c + 8, 2) & ~0x7000) | (__builtin_ffs(n) - 8) << 12, 2); return (n); }
#define pci_get_max_read_req(d)	fb_readrq(d)
#define pci_set_max_read_req(d, n) fb_set_readrq(d, n)
#define pci_get_max_payload(d)	(128 << (fb_pci_read(d, fb_expcap(d) + 8, 2) >> 5 & 7))
#define pcie_read_config(d, r, w) fb_pci_read(d, fb_expcap(d) + (r), w)
#define pcie_write_config(d, r, v, w) fb_pci_write(d, fb_expcap(d) + (r), v, w)
#include "pcireg.h"

/* ---- interfaces ---- */
#define if_t			fb_if_t
#define IFF_DRV_RUNNING		0x40
#define IFF_DRV_OACTIVE		0x400
#undef IFF_RUNNING
#undef IFF_PPROMISC
#define IFF_KNOWSEPOCH		0
#define IFF_NEEDSEPOCH		0
#undef IFCAP_VLAN_MTU
#undef IFCAP_VLAN_HWTAGGING
#undef IFCAP_WOL
#undef IFCAP_LRO
#define IFCAP_RXCSUM		(1 << 0)
#define IFCAP_TXCSUM		(1 << 1)
#define IFCAP_VLAN_MTU		(1 << 3)
#define IFCAP_VLAN_HWTAGGING	(1 << 4)
#define IFCAP_JUMBO_MTU		(1 << 5)
#define IFCAP_POLLING		(1 << 6)
#define IFCAP_VLAN_HWCSUM	(1 << 7)
#define IFCAP_TSO4		(1 << 8)
#define IFCAP_TSO6		(1 << 9)
#define IFCAP_LRO		(1 << 10)
#define IFCAP_WOL_UCAST		(1 << 11)
#define IFCAP_WOL_MCAST		(1 << 12)
#define IFCAP_WOL_MAGIC		(1 << 13)
#define IFCAP_TOE4		(1 << 14)
#define IFCAP_TOE6		(1 << 15)
#define IFCAP_VLAN_HWFILTER	(1 << 16)
#define IFCAP_VLAN_HWTSO	(1 << 18)
#define IFCAP_LINKSTATE		(1 << 19)
#define IFCAP_NETMAP		(1 << 20)
#define IFCAP_RXCSUM_IPV6	(1 << 21)
#define IFCAP_TXCSUM_IPV6	(1 << 22)
#define IFCAP_HWSTATS		(1 << 23)
#define IFCAP_TXRTLMT		(1 << 24)
#define IFCAP_HWRXTSTMP		(1 << 25)
#define IFCAP_MEXTPG		(1 << 26)
#define IFCAP_TXTLS4		(1 << 27)
#define IFCAP_TXTLS6		(1 << 28)
#define IFCAP_VXLAN_HWCSUM	(1 << 29)
#define IFCAP_VXLAN_HWTSO	(1 << 30)
#define IFCAP_TXTLS		(IFCAP_TXTLS4 | IFCAP_TXTLS6)
#define IFCAP_HWCSUM		(IFCAP_RXCSUM | IFCAP_TXCSUM)
#define IFCAP_HWCSUM_IPV6	(IFCAP_RXCSUM_IPV6 | IFCAP_TXCSUM_IPV6)
#define IFCAP_TSO		(IFCAP_TSO4 | IFCAP_TSO6)
#define IFCAP_WOL		(IFCAP_WOL_UCAST | IFCAP_WOL_MCAST | IFCAP_WOL_MAGIC)
#define IFCAP_TOE		(IFCAP_TOE4 | IFCAP_TOE6)
#undef LINK_STATE_UP
#undef LINK_STATE_DOWN
#undef LINK_STATE_UNKNOWN
#define LINK_STATE_UNKNOWN	0
#define LINK_STATE_DOWN		2
#define LINK_STATE_UP		4
#define ift_counter		int
#define IFCOUNTER_IPACKETS	0
#define IFCOUNTER_IERRORS	1
#define IFCOUNTER_OPACKETS	2
#define IFCOUNTER_OERRORS	3
#define IFCOUNTER_COLLISIONS	4
#define IFCOUNTER_IBYTES	5
#define IFCOUNTER_OBYTES	6
#define IFCOUNTER_IMCASTS	7
#define IFCOUNTER_OMCASTS	8
#define IFCOUNTER_IQDROPS	9
#define IFCOUNTER_OQDROPS	10
#define IFCOUNTER_NOPROTO	11
#undef IF_Kbps
#undef IF_Mbps
#undef IF_Gbps
#define IF_Kbps(x)		((uint64_t)(x) * 1000)
#define IF_Mbps(x)		(IF_Kbps((x) * 1000))
#define IF_Gbps(x)		(IF_Mbps((x) * 1000ULL))
#undef IFT_ETHER
#define IFT_ETHER		0x06
#define FB_IFP(i)		(&(i)->ac.ac_if)
#undef if_alloc
#define if_alloc(t)		fb_if_alloc()
#define if_gethandle(t)		fb_if_alloc()
#define if_alloc_dev(t, d)	fb_if_alloc_dev(d)
static __inline fb_if_t fb_if_alloc_dev(fb_device_t d) { fb_if_t i = fb_if_alloc(); i->dev = d; return (i); }
#define if_free(i)		fb_if_free(i)
#define if_initname(i, n, u)	(((i)->dev = (i)->dev), fb_if_name(i, n, u))
#define if_setdev(i, d)		((i)->dev = (d))
#define if_name(i)		((const char *)FB_IFP(i)->if_xname)
#define if_printf(i, f, ...)	printf("%s: " f, FB_IFP(i)->if_xname, ##__VA_ARGS__)
#define if_getdunit(i)		((i)->unit)
#define if_getindex(i)		0
#define if_setsoftc(i, s)	((i)->softc = (s))
#define if_getsoftc(i)		((i)->softc)
#define if_setinitfn(i, f)	((i)->init = (void (*)(void *))(f))
#define if_setioctlfn(i, f)	((i)->ioctl = (f))
#define if_setstartfn(i, f)	((i)->start = (f))
#define if_settransmitfn(i, f)	((i)->transmit = (f))
#define if_setqflushfn(i, f)	((i)->qflush = (f))
#define if_setgetcounterfn(i, f) ((i)->counter = (f))
#define if_getflags(i)		((int)FB_IFP(i)->if_flags | ((i)->ac.ac_multirangecnt > 0 ? IFF_ALLMULTI : 0))
#define if_setflags(i, f)	(FB_IFP(i)->if_flags = (f))
#define if_setflagbits(i, s, c)	(FB_IFP(i)->if_flags = (FB_IFP(i)->if_flags & ~(c)) | (s))
#define if_getdrvflags(i)	((i)->drv_flags)
#define if_setdrvflags(i, f)	((i)->drv_flags = (f), fb_if_running(i))
#define if_setdrvflagbits(i, s, c) ((i)->drv_flags = ((i)->drv_flags & ~(c)) | (s), fb_if_running(i))
#define if_getcapabilities(i)	((i)->capabilities)
#define if_setcapabilities(i, c) ((i)->capabilities = fb_if_caps(c))
#define if_setcapabilitiesbit(i, s, c) ((i)->capabilities = fb_if_caps(((i)->capabilities & ~(c)) | (s)))
#define if_getcapenable(i)	((i)->capenable)
#define if_setcapenable(i, c)	((i)->capenable = fb_if_caps(c))
#define if_setcapenablebit(i, s, c) ((i)->capenable = fb_if_caps(((i)->capenable & ~(c)) | (s)))
#define if_togglecapenable(i, c) ((i)->capenable = fb_if_caps((i)->capenable ^ (c)))
#define if_getcapabilities2(i)	0
#define if_setcapabilities2bit(i, s, c) do { } while (0)
#define if_getcapenable2(i)	0
#define if_sethwassist(i, h)	((i)->hwassist = (h))
#define if_sethwassistbits(i, s, c) ((i)->hwassist = ((i)->hwassist & ~(uint64_t)(c)) | (s))
#define if_togglehwassist(i, h)	((i)->hwassist ^= (h))
#define if_gethwassist(i)	((i)->hwassist)
#define if_clearhwassist(i)	((i)->hwassist = 0)
#define if_sethwtsomax(i, n)	do { } while (0)
#define if_sethwtsomaxsegcount(i, n) do { } while (0)
#define if_sethwtsomaxsegsize(i, n) do { } while (0)
#define if_gethwtsomax(i)	0
#define if_setsendqlen(i, n)	((i)->sendmax = MAX((int)(n), 128))
#define if_setsendqready(i)	do { } while (0)
#define if_setifheaderlen(i, n)	do { } while (0)
#define if_setmtu(i, n)		(FB_IFP(i)->if_mtu = (n))
#define if_getmtu(i)		((int)FB_IFP(i)->if_mtu)
#define if_setbaudrate(i, b)	(FB_IFP(i)->if_baudrate = (b))
#define if_getbaudrate(i)	(FB_IFP(i)->if_baudrate)
#define if_getlladdr(i)		((char *)(i)->ac.ac_enaddr)
#define if_getlinkstate(i)	((int)FB_IFP(i)->if_link_state)
#define if_link_state_change(i, s) fb_if_link(i, s)
#define if_getbpf(i)		NULL
#define if_getvnet(i)		NULL
#define if_getnetmapadapter(i)	NULL
#define if_vlantrunkinuse(i)	0
#define if_getllsoftc(i)	NULL
#define if_getpcp(i)		0xff
#define if_getnumadomain(i)	0
#define IF_NODOM		255
#define if_rele(i)		do { } while (0)
#define if_ref(i)		do { } while (0)
#define if_down(i)		do { } while (0)
#define if_input(i, m)		fb_if_input(i, m)
#define if_dequeue(i)		fb_if_dequeue(i)
#define if_sendq_empty(i)	ml_empty(&(i)->sendq)
#define if_sendq_prepend(i, m)	fb_if_prepend(i, m)
#define if_qflush(i)		do { } while (0)
#define if_inc_counter(i, w, n)	fb_if_count(i, w, n)
#define if_get_counter_default(i, w) ((i)->cnt[w])
#define if_foreach_llmaddr(i, f, a) fb_if_foreach_multi(i, f, a)
#define if_foreach_lladdr(i, f, a) fb_if_foreach_uni(i, f, a)
#define if_llmaddr_count(i)	fb_if_nmulti(i)
#undef LLADDR
#define LLADDR(s)		((caddr_t)(s)->sdl_data)
#undef ether_ifattach
#undef ether_ifdetach
#define ether_ifattach(i, a)	fb_if_attach(i, a)
#define ether_ifdetach(i)	fb_if_detach(i)
#undef ether_ioctl
#define ether_ioctl(i, c, d)	fb_if_ioctl(i, c, (caddr_t)(d))
#define ether_poll_register(f, i) EOPNOTSUPP
#define ether_poll_deregister(i) 0
#define ether_gen_addr(i, a)	arc4random_buf(a, 6)
#undef BPF_MTAP
#define BPF_MTAP(i, m)		do { } while (0)
#define ETHER_BPF_MTAP(i, m)	do { } while (0)
#define ether_bpf_mtap_if(i, m)	do { } while (0)
#define bpf_mtap_if(i, m)	do { } while (0)
#define VLAN_CAPABILITIES(i)	do { } while (0)
#define ETHER_MAX_LEN_JUMBO_FB	9018
#ifndef ETHERMTU_JUMBO
#define ETHERMTU_JUMBO		(ETHER_MAX_LEN_JUMBO_FB - ETHER_HDR_LEN - ETHER_CRC_LEN)
#endif
#define EVL_TAG(x)		EVL_VLANOFTAG(x)
#define arp_ifinit(i, a)	do { } while (0)
#define ifunit_ref(n)		NULL
#define DEBUGNET_DEFINE(d)	struct fb_nothing
#define DEBUGNET_SET(i, d)	do { } while (0)
#define DEBUGNET_NOTIFY_MTU(i)	do { } while (0)
#define EVENTHANDLER_REGISTER(...) NULL
#define EVENTHANDLER_DEREGISTER(...) do { } while (0)
#define eventhandler_tag	void *
#define NET_EPOCH_ENTER(e)	do { } while (0)
#define NET_EPOCH_EXIT(e)	do { } while (0)
#define NET_EPOCH_ASSERT()	do { } while (0)
#define CURVNET_SET(v)		do { } while (0)
#define CURVNET_RESTORE()	do { } while (0)
struct epoch_tracker { int none; };
/* what this kernel never asks for, but the drivers have an answer to */
#define SIOCSIFCAP		_IOW('i', 230, struct ifreq)
#define SIOCGI2C		_IOWR('i', 231, struct ifreq)
#define SIOCGIFXMEDIA		_IOWR('i', 232, struct ifreq)
#define SIOCGIFRSSKEY		_IOWR('i', 233, struct ifreq)
#define SIOCGIFRSSHASH		_IOWR('i', 234, struct ifreq)
#define SIOCSIFCAPNV		_IOW('i', 235, struct ifreq)
#define SIOCGIFCAPNV		_IOWR('i', 236, struct ifreq)
#define ifr_reqcap		ifr_ifru.ifru_metric
#define ifr_curcap		ifr_ifru.ifru_metric
#define ifr_data_get_ptr(r)	((void *)(((struct ifreq *)(r))->ifr_data))
struct ifi2creq { uint8_t dev_addr, offset, len, spare0; uint32_t spare1; uint8_t data[8]; };

/* the kinds of cables: those that OpenBSD has no name for */
#include "media.h"

#define ifmedia_init(m, k, c, s) ifmedia_init(m, k, (void *)(c), (void *)(s))
#define ifmedia_removeall(m)	ifmedia_delete_instance(m, IFM_INST_ANY)
#define ifmedia_ioctl(i, r, m, c) ifmedia_ioctl(&(i)->ac.ac_if, r, m, c)

static inline char *fb_strcpy(char *d, const char *s) { char *p = d; while ((*p++ = *s++) != 0) ; return (d); }
static inline char *fb_strcat(char *d, const char *s) { fb_strcpy(d + strlen(d), s); return (d); }
#define strcpy(d, s)		fb_strcpy(d, s)
#define strcat(d, s)		fb_strcat(d, s)

/* ---- packets ---- */
#define M_FLAG_BITS		""
#define CSUM_BITS		""
#define ext_type		ext_free_fn
enum { EXT_CLUSTER = 1, EXT_SFBUF, EXT_JUMBOP, EXT_JUMBO9, EXT_JUMBO16, EXT_PACKET, EXT_MBUF, EXT_RXRING, EXT_VENDOR1, EXT_EXTREF = 200, EXT_NET_DRV = 252, EXT_MOD_TYPE, EXT_DISPOSABLE };
#define rcvif			ph_cookie
#define flowid			ph_flowid
#define tso_segsz		ph_mss
#define csum_data		ph_rtableid
#define M_HASHTYPE_NONE		0
#define M_HASHTYPE_OPAQUE	1
#define M_HASHTYPE_OPAQUE_HASH	1
#define M_HASHTYPE_RSS_IPV4	2
#define M_HASHTYPE_RSS_TCP_IPV4	3
#define M_HASHTYPE_RSS_IPV6	4
#define M_HASHTYPE_RSS_TCP_IPV6	5
#define M_HASHTYPE_RSS_IPV6_EX	6
#define M_HASHTYPE_RSS_TCP_IPV6_EX 7
#define M_HASHTYPE_RSS_UDP_IPV4	8
#define M_HASHTYPE_RSS_UDP_IPV6	9
#define M_HASHTYPE_RSS_UDP_IPV6_EX 10
#define M_HASHTYPE_GET(m)	0
#define M_HASHTYPE_SET(m, t)	do { } while (0)
#define M_HASHTYPE_TEST(m, t)	0
#define M_HASHTYPE_CLEAR(m)	do { } while (0)
#define M_HASHTYPE_ISHASH(m)	0
#define CSUM_IP			0x0001
#define CSUM_IP_UDP		0x0002
#define CSUM_IP_TCP		0x0004
#define CSUM_IP_TSO		0x0010
#define CSUM_IP6_UDP		0x0020
#define CSUM_IP6_TCP		0x0040
#define CSUM_IP6_TSO		0x0080
#define CSUM_UDP		CSUM_IP_UDP
#define CSUM_TCP		CSUM_IP_TCP
#define CSUM_UDP_IPV6		CSUM_IP6_UDP
#define CSUM_TCP_IPV6		CSUM_IP6_TCP
#define CSUM_SCTP		0
#define CSUM_SCTP_IPV6		0
#define CSUM_IP_SCTP		0
#define CSUM_IP6_SCTP		0
#define CSUM_TSO		(CSUM_IP_TSO | CSUM_IP6_TSO)
#define CSUM_DELAY_DATA		(CSUM_IP_UDP | CSUM_IP_TCP)
#define CSUM_DELAY_DATA_IPV6	(CSUM_IP6_UDP | CSUM_IP6_TCP)
#define CSUM_L3_CALC		0x0100
#define CSUM_L3_VALID		0x0200
#define CSUM_L4_CALC		0x0400
#define CSUM_L4_VALID		0x0800
#define CSUM_IP_CHECKED		CSUM_L3_CALC
#define CSUM_IP_VALID		CSUM_L3_VALID
#define CSUM_DATA_VALID		CSUM_L4_CALC
#define CSUM_PSEUDO_HDR		CSUM_L4_VALID
#define CSUM_DATA_VALID_IPV6	CSUM_L4_CALC
#define CSUM_ENCAP_VXLAN	0
#define CSUM_SND_TAG		0
#undef MJUMPAGESIZE
#undef MJUM9BYTES
#undef MJUM16BYTES
#define MJUMPAGESIZE		4096
#define MJUM9BYTES		(9 * 1024)
#define MJUM16BYTES		(16 * 1024)
#ifndef MCLSHIFT
#define MCLSHIFT		11
#endif
#define MT_NOINIT		MT_DATA
#undef MINCLSIZE
#define MINCLSIZE		(MHLEN + 1)	/* (what fits in one without a cluster: they copy as much there) */
#define M_NOFREE		0
#define M_EXTPG			0
#undef m_getcl
#undef m_getjcl
#undef m_gethdr
#undef m_get
#undef m_get2
#undef m_getm
#define m_getjcl(h, t, f, n)	fb_getjcl(h, f, n, ((f) & M_PKTHDR) != 0)
#define m_getcl(h, t, f)	fb_getjcl(h, f, MCLBYTES, ((f) & M_PKTHDR) != 0)
#define m_gethdr(h, t)		fb_getjcl(h, 0, 0, 1)
#define m_gethdr_raw(h, t)	fb_getjcl(h, 0, 0, 1)
#define m_get(h, t)		fb_getjcl(h, 0, 0, 0)
#define m_get2(n, h, t, f)	fb_getjcl(h, f, (n) > MHLEN ? (n) : 0, ((f) & M_PKTHDR) != 0)
#undef m_defrag
#define m_defrag(m, h)		fb_defrag(m, h)
#define m_collapse(m, h, n)	fb_collapse(m, h, n)
#define m_append(m, n, p)	fb_append(m, n, p)
#undef m_dup
#define m_dup(m, h)		m_dup_pkt(m, 0, h)
#define mtodo(m, o)		((void *)((m)->m_data + (o)))
#define m_init(m, h, t, f)	0
#define M_ASSERTPKTHDR(m)	do { } while (0)
#define M_ASSERTVALID(m)	do { } while (0)
#define M_WRITABLE(m)		1
#define if_setrcvif(m, i)	((m)->m_pkthdr.ph_cookie = (i))
#define m_snd_tag		fb_nothing_tag
#define mbufq			mbuf_list
#define mbufq_init(q, n)	ml_init(q)
#define mbufq_first(q)		((q)->ml_head)
#define mbufq_enqueue(q, m)	(ml_enqueue(q, m), 0)
#define mbufq_dequeue(q)	ml_dequeue(q)
#define mbufq_len(q)		ml_len(q)
#define mbufq_drain(q)		ml_purge(q)

#define buf_ring		fb_ring
#define buf_ring_alloc(n, t, f, l) fb_ring_alloc(n)
#define buf_ring_free(r, t)	fb_ring_free(r)
#define buf_ring_enqueue(r, p)	fb_ring_put(r, p)
#define buf_ring_dequeue_sc(r)	fb_ring_get(r)
#define buf_ring_dequeue_mc(r)	fb_ring_get(r)
#define buf_ring_peek(r)	fb_ring_peek(r)
#define buf_ring_advance_sc(r)	fb_ring_advance(r)
#define buf_ring_putback_sc(r, p) fb_ring_putback(r, p)
#define buf_ring_empty(r)	(fb_ring_count(r) == 0)
#define buf_ring_full(r)	(fb_ring_count(r) == (r)->size - 1)
#define buf_ring_count(r)	fb_ring_count(r)
static __inline int fb_drbr_enqueue(struct fb_ring *r, struct mbuf *m) { int e = fb_ring_put(r, m); if (e != 0) m_freem(m); return (e); }
#define drbr_enqueue(i, r, m)	fb_drbr_enqueue(r, m)
#define drbr_dequeue(i, r)	((struct mbuf *)fb_ring_get(r))
#define drbr_peek(i, r)		((struct mbuf *)fb_ring_peek(r))
#define drbr_advance(i, r)	fb_ring_advance(r)
#define drbr_putback(i, r, m)	fb_ring_putback(r, m)
#define drbr_empty(i, r)	(fb_ring_count(r) == 0)
#define drbr_inuse(i, r)	fb_ring_count(r)
#define drbr_needs_enqueue(i, r) (fb_ring_count(r) != 0)
#define drbr_flush(i, r)	do { struct mbuf *_m; while ((_m = fb_ring_get(r)) != NULL) m_freem(_m); } while (0)
#define drbr_free(r, t)		do { drbr_flush(NULL, r); fb_ring_free(r); } while (0)

/* LRO: the frames go up as they came */
struct lro_ctrl { fb_if_t ifp; uint64_t lro_queued, lro_flushed, lro_bad_csum; int lro_cnt, lro_mbuf_count; void *lro_active; };
#define tcp_lro_init(l)		0
#define tcp_lro_init_args(l, i, a, b) 0
#define tcp_lro_free(l)		do { } while (0)
#define tcp_lro_rx(l, m, c)	(-1)
#define tcp_lro_queue_mbuf(l, m) fb_if_input((l)->ifp, m)
#define tcp_lro_flush_all(l)	do { } while (0)
#define tcp_lro_flush_inactive(l, t) do { } while (0)
#define TCP_LRO_CANNOT		(-1)
#undef TCP_LRO_ENTRIES
#define TCP_LRO_ENTRIES		8

#define tcp_get_flags(t)	((t)->th_flags)
#define tcp_set_flags(t, f)	((t)->th_flags = (f))
static __inline u_short fb_addword(u_short a, u_short b) { u_int s = a + b; return ((s & 0xffff) + (s >> 16)); }
static __inline u_short fb_pseudo(u_int a, u_int b, u_int c) { uint64_t s = (uint64_t)a + b + c; s = (s & 0xffffffff) + (s >> 32); s = (s & 0xffff) + (s >> 16); s = (s & 0xffff) + (s >> 16); return ((s & 0xffff) + (s >> 16)); }
#define in_addword(a, b)	fb_addword(a, b)
#define in_pseudo(a, b, c)	fb_pseudo(a, b, c)
#define in_cksum_hdr(ip)	0
#define in6_cksum_pseudo(ip, n, p, c) 0

/* ---- knobs, counters and devices for programs: there are none ---- */
struct sysctl_ctx_list { int none; };
struct sysctl_oid { int none; };
/* (there is no tree of these, but a driver may take NULL for "no memory" and give up) */
static struct sysctl_oid fb_oid __unused;
struct sysctl_oid_list { int none; };
struct sysctl_req { void *newptr, *oldptr; size_t oldlen, newlen; struct proc *td; };
#define SYSCTL_HANDLER_ARGS	struct sysctl_oid *oidp, void *arg1, intmax_t arg2, struct sysctl_req *req
#define SYSCTL_DECL(...)	struct fb_nothing
#define SYSCTL_NODE(...)	struct fb_nothing
#define SYSCTL_INT(...)		struct fb_nothing
#define SYSCTL_UINT(...)	struct fb_nothing
#define SYSCTL_LONG(...)	struct fb_nothing
#define SYSCTL_ULONG(...)	struct fb_nothing
#define SYSCTL_BOOL(...)	struct fb_nothing
#define SYSCTL_STRING(...)	struct fb_nothing
#define SYSCTL_CONST_STRING(...) struct fb_nothing
#define SYSCTL_PROC(...)	struct fb_nothing
#define SYSCTL_CHILDREN(o)	((struct sysctl_oid_list *)&fb_oid)
#define SYSCTL_STATIC_CHILDREN(...) ((struct sysctl_oid_list *)&fb_oid)
#define SYSCTL_PARENT(o)	(&fb_oid)
#define SYSCTL_ADD_NODE(...)	(&fb_oid)
#define SYSCTL_ADD_PROC(...)	(&fb_oid)
#define SYSCTL_ADD_INT(...)	(&fb_oid)
#define SYSCTL_ADD_UINT(...)	(&fb_oid)
#define SYSCTL_ADD_LONG(...)	(&fb_oid)
#define SYSCTL_ADD_ULONG(...)	(&fb_oid)
#define SYSCTL_ADD_QUAD(...)	(&fb_oid)
#define SYSCTL_ADD_UQUAD(...)	(&fb_oid)
#define SYSCTL_ADD_U8(...)	(&fb_oid)
#define SYSCTL_ADD_U16(...)	(&fb_oid)
#define SYSCTL_ADD_U32(...)	(&fb_oid)
#define SYSCTL_ADD_U64(...)	(&fb_oid)
#define SYSCTL_ADD_BOOL(...)	(&fb_oid)
#define SYSCTL_ADD_STRING(...)	(&fb_oid)
#define SYSCTL_ADD_CONST_STRING(...) (&fb_oid)
#define SYSCTL_ADD_COUNTER_U64(...) (&fb_oid)
#define SYSCTL_ADD_UMA_CUR(...)	(&fb_oid)
#define sysctl_handle_int(...)	0
#define sysctl_handle_quad(...)	0
#define sysctl_handle_long(...)	0
#define sysctl_handle_64(...)	0
#define sysctl_handle_32(...)	0
#define sysctl_handle_16(...)	0
#define sysctl_handle_8(...)	0
#define sysctl_handle_bool(...)	0
#define sysctl_handle_string(...) 0
#define sysctl_wire_old_buffer(...) 0
#define sysctl_ctx_init(c)	do { } while (0)
#define sysctl_ctx_free(c)	0
#define SYSCTL_OUT(...)		0
#define SYSCTL_IN(...)		0
#define sysctl_wlock()		do { } while (0)
#define sysctl_wunlock()	do { } while (0)
#define OID_AUTO		(-1)
#undef CTLTYPE_INT
#define CTLTYPE_INT		0
#define CTLTYPE_UINT		0
#undef CTLTYPE_STRING
#define CTLTYPE_STRING		0
#define CTLFLAG_RD		0
#define CTLFLAG_RW		0
#define CTLFLAG_RDTUN		0
#define CTLFLAG_RWTUN		0
#define CTLFLAG_MPSAFE		0
#define CTLFLAG_SKIP		0
#define TUNABLE_INT(n, v)	struct fb_nothing
#define TUNABLE_INT_FETCH(n, v)	0
#define TUNABLE_LONG_FETCH(n, v) 0
#define TUNABLE_ULONG_FETCH(n, v) 0
#define TUNABLE_STR_FETCH(n, v, l) 0
#define TUNABLE_BOOL_FETCH(n, v) 0
typedef uint64_t		*fb_counter;
#define counter_u64_t		fb_counter
#define counter_u64_alloc(f)	((fb_counter)fb_malloc(8, (f) | M_ZERO))
#define counter_u64_free(c)	fb_free(c)
#define counter_u64_add(c, n)	(*(c) += (n))
#define counter_u64_add_protected(c, n) (*(c) += (n))
#define counter_u64_fetch(c)	(*(c))
#define counter_u64_zero(c)	(*(c) = 0)
#define counter_enter()		do { } while (0)
#define counter_exit()		do { } while (0)
#define cdev			fb_cdev
#define cdevsw			fb_cdevsw
struct fb_cdev { void *si_drv1, *si_drv2; };
typedef int			fb_d_ioctl(struct fb_cdev *, u_long, caddr_t, int, struct proc *);
typedef int			fb_d_open(struct fb_cdev *, int, int, struct proc *);
#undef d_ioctl_t
#undef d_open_t
#undef d_close_t
#define d_ioctl_t		fb_d_ioctl
#define d_open_t		fb_d_open
#define d_close_t		fb_d_open
struct fb_cdevsw { int d_version, d_flags; const char *d_name; fb_d_open *d_open, *d_close; fb_d_ioctl *d_ioctl; void *d_mmap; };
#define D_VERSION		0
#define make_dev(w, u, ui, g, m, ...) ((struct fb_cdev *)fb_malloc(sizeof(struct fb_cdev), M_WAITOK | M_ZERO))
#define destroy_dev(d)		fb_free(d)
#define dev2unit(d)		0
#define UID_ROOT		0
#define GID_WHEEL		0
#define thread			proc

/* text that is put together */
struct sbuf { char *s_buf; int s_len, s_size; };
#define SBUF_FIXEDLEN		0
#define SBUF_AUTOEXTEND		0
#define SBUF_INCLUDENUL		0

/* firmware from a file */
struct firmware { const char *name; const void *data; size_t datasize; unsigned int version; };
#define FIRMWARE_UNLOAD		1
static __inline const struct firmware *fb_firmware_get(const char *n) { struct firmware *f = fb_malloc(sizeof(*f), M_WAITOK | M_ZERO); f->name = n; if ((f->data = fb_firmware_here(n, &f->datasize)) == NULL && (f->data = fb_firmware(n, &f->datasize)) == NULL) { fb_free(f); return (NULL); } return (f); }
#define firmware_get(n)		fb_firmware_get(n)
#define firmware_put(f, x)	do { if (fb_firmware_here((f)->name, NULL) == NULL) fb_free(__DECONST(void *, (f)->data)); fb_free(__DECONST(void *, f)); } while (0)
#define firmware_register(n, p, l, v, u) (fb_firmware_add(n, p, l), (const struct firmware *)(p))
#define firmware_unregister(n)	0

/* ---- and what only some of them ask for ---- */
#define BITSET_DEFINE(t, n)	struct t { unsigned long __bits[howmany(n, 64)]; }
#define BIT_ZERO(n, p)		memset((p)->__bits, 0, sizeof((p)->__bits))
#define BIT_SET(n, b, p)	((p)->__bits[(b) / 64] |= 1UL << (b) % 64)
#define BIT_CLR(n, b, p)	((p)->__bits[(b) / 64] &= ~(1UL << (b) % 64))
#define BIT_ISSET(n, b, p)	((FB_GET(&(p)->__bits[(b) / 64]) >> (b) % 64 & 1) != 0)
#define BIT_SET_ATOMIC(n, b, p)	FB_OR(&(p)->__bits[(b) / 64], 1UL << (b) % 64)
#define BIT_CLR_ATOMIC(n, b, p)	FB_AND(&(p)->__bits[(b) / 64], ~(1UL << (b) % 64))
#define TICKS_2_MSEC(t)		((t) * 1000 / hz)
#define TICKS_2_USEC(t)		((t) * (1000000 / hz))
#define atomic_load_8(p)	FB_GET(p)
#define atomic_load_16(p)	FB_GET(p)
#define atomic_load_bool(p)	FB_GET(p)
#define atomic_load_acq_8(p)	FB_GET(p)
#define atomic_load_acq_16(p)	FB_GET(p)
#define atomic_store_8(p, v)	FB_PUT(p, v)
#define atomic_store_16(p, v)	FB_PUT(p, v)
#define atomic_store_64(p, v)	FB_PUT(p, v)
#define atomic_store_bool(p, v)	FB_PUT(p, v)
#define atomic_store_rel_8(p, v) FB_PUT(p, v)
#define atomic_store_rel_16(p, v) FB_PUT(p, v)
#define atomic_add_rel_32(p, v)	FB_ADD(p, v)
#define atomic_cmpset_rel_32(p, o, n) FB_CAS(p, o, n)
#define atomic_cmpset_acq_32(p, o, n) FB_CAS(p, o, n)
#define atomic_readandclear_ptr(p) __atomic_exchange_n(p, 0, __ATOMIC_SEQ_CST)
#define callout_reset_curcpu(c, t, f, a) callout_reset(c, t, f, a)
#define VPRC_WIRE_COUNT(n)	0		/* (nobody knows here who still has a page: it is not used twice) */
#define CPU_FIRST()		0
#define CPU_NEXT(i)		0
#define roundup_pow_of_two(x)	(1UL << flsl((unsigned long)(x) - 1))
#define rounddown_pow_of_two(x)	(1UL << (flsl((unsigned long)(x)) - 1))
#define readl(a)		(*(volatile uint32_t *)(a))
#define readq(a)		(*(volatile uint64_t *)(a))
#define writel(a, v)		(*(volatile uint32_t *)(a) = (v))
#define writeq(a, v)		(*(volatile uint64_t *)(a) = (v))
#define bus_write_multi_1(r, o, p, n) do { size_t _i; for (_i = 0; _i < (n); _i++) bus_write_1(r, o, ((const uint8_t *)(p))[_i]); } while (0)
#define bus_get_resource_count(d, t, i) fb_res_size(d, t, i)
#define bus_get_resource_start(d, t, i) fb_res_start(d, t, i)
#define CSUM_DELAY_IP		CSUM_IP
#define SIOCGPRIVATE_0		_IOWR('i', 240, struct ifreq)
#define SIOCGPRIVATE_1		_IOWR('i', 241, struct ifreq)
#define sema			fb_sema
#define sema_init(s, n, w)	fb_sema_init(s, n)
#define sema_destroy(s)		do { } while (0)
#define sema_post(s)		fb_sema_post(s)
#define sema_wait(s)		((void)fb_sema_wait(s, 0))
#define sema_timedwait(s, t)	fb_sema_wait(s, t)
struct pci_map { uint64_t pm_value; };
static __inline struct pci_map *pci_find_bar(fb_device_t d, int reg) { static struct pci_map m; m.pm_value = fb_pci_read(d, reg, 4); return (m.pm_value != 0 ? &m : NULL); }

#undef ifnet
#define ifnet			fb_if
#define bintime_clear(b)	((b)->sec = 0, (b)->frac = 0)
#define bintime_isset(b)	((b)->sec != 0 || (b)->frac != 0)
#define bintime_sub(a, b)	bintimesub(a, b, a)
#define bttosbt(b)		((sbintime_t)((uint64_t)(b).sec << 32 | (b).frac >> 32))
#define getbintime(b)		do { struct timespec _t; getnanotime(&_t); TIMESPEC_TO_BINTIME(&_t, b); } while (0)
#define cpu_ticks()		freetnu_uptime_us()
#define cputick2usec(t)		(t)
uint64_t freetnu_uptime_us(void);
#define tvtohz(t)		((int)((t)->tv_sec * hz + ((t)->tv_usec + tick - 1) / tick) + 1)
#define bus_dma_tag_set_domain(t, d) 0
struct cv { int none; };
#define cv_init(c, n)		((c)->none = 0)
#define cv_destroy(c)		do { } while (0)
#define cv_wait(c, m)		((void)fb_sleep(c, m, "fbcv", 0))
#define cv_timedwait(c, m, t)	fb_sleep(c, m, "fbcv", t)
#define cv_signal(c)		wakeup_one(c)
#define cv_broadcast(c)		wakeup(c)
#define devclass_t		void *
#define devclass_find(n)	((void *)(n))
#define devclass_get_maxunit(c)	16
#define devclass_get_softc(c, n) fb_softc_of((const char *)(c), n)
#define osreldate		__FreeBSD_version
#define ostype			"FreeBSD"
struct ifrsskey { char ifrk_name[IFNAMSIZ]; uint8_t ifrk_func, ifrk_spare0; uint16_t ifrk_keylen; uint8_t ifrk_key[128]; };
struct ifrsshash { char ifrh_name[IFNAMSIZ]; uint8_t ifrh_func, ifrh_spare0; uint16_t ifrh_spare1; uint32_t ifrh_types; };
#define RSS_FUNC_TOEPLITZ	2
#define RSS_TYPE_IPV4		0x01
#define RSS_TYPE_TCP_IPV4	0x02
#define RSS_TYPE_IPV6		0x04
#define RSS_TYPE_TCP_IPV6	0x10
#define RSS_TYPE_UDP_IPV4	0x80
#define RSS_TYPE_UDP_IPV6	0x100
static __inline int fb_sprintf(char *b, const char *f, ...) { va_list a; int n; va_start(a, f); n = vsnprintf(b, 256, f, a); va_end(a); return (n); }
#define sprintf			fb_sprintf

/* ---- memory that packets point into ---- */
#undef MEXTADD
#define MEXTADD(m, b, n, f, a1, a2, fl, t) fb_mextadd(m, b, n, f, a1, a2)
#define ext_arg1		ext_arg
#define ext_arg2		ext_buf
void	fb_mextadd(struct mbuf *, void *, u_int, void (*)(struct mbuf *), void *, void *);
/* (a page is its count here: its memory comes with the address, all of it at once) */
struct fb_page { u_int ref_count; };
#define vm_page_t		struct fb_page *
#define VM_ALLOC_WIRED		1
#define VM_ALLOC_WAITOK		2
#define VM_ALLOC_ZERO		4
#undef VPRC_WIRE_COUNT
#define VPRC_WIRE_COUNT(n)	(n)
static __inline struct fb_page *vm_page_alloc_noobj(int f) { struct fb_page *p = fb_malloc(sizeof(*p), M_WAITOK | M_ZERO); p->ref_count = 1; return (p); }
#define vm_page_free(p)		fb_free(p)
#define vm_page_wire(p)		FB_ADD(&(p)->ref_count, 1)
#define vm_page_unwire_noq(p)	(__atomic_sub_fetch(&(p)->ref_count, 1, __ATOMIC_SEQ_CST) == 0)
#define kva_alloc(n)		((vm_offset_t)fb_contigmalloc(n, M_WAITOK | M_ZERO, 0, ~0UL, PAGE_SIZE, 0))
#define kva_free(a, n)		fb_contigfree((void *)(a), n)
#define pmap_qenter(a, p, n)	do { } while (0)
#define pmap_qremove(a, n)	do { } while (0)

/* ---- the rest ---- */
#define PRIu64			"llu"
#define PRIx64			"llx"
#define vm_size_t		vsize_t
#define VM_MEMATTR_WRITE_COMBINING 1
#define pmap_change_attr(a, n, m) 0		/* (as it is mapped: right, if not the fastest) */
#define PCI_ID_RID		0
#define pci_get_id(d, w, p)	(*(p) = pci_get_rid(d), 0)
#define osrelease		"15.0"
#define sysctl_register_oid(o)	do { } while (0)
#define sysctl_unregister_oid(o) 0
#define ta_pending		pending
#define r_bustag		t
#define r_bushandle		h
#define ip6_lasthdr(m, o, p, n)	fb_ip6_lasthdr(m, o, n)
int	fb_ip6_lasthdr(struct mbuf *, int, int *);
long	fb_strtol(const char *, char **, int);
#define strtol(s, e, b)		fb_strtol(s, e, b)
#define strtoul(s, e, b)	((unsigned long)fb_strtol(s, e, b))
#undef m_copydata
#define m_copydata(m, o, n, p)	m_copydata((struct mbuf *)(m), o, n, p)
#undef m_copyback
#define m_copyback(m, o, n, p)	((void)(m_copyback)(m, o, n, p, M_NOWAIT))

#define PRIu16			"hu"
#define SYSCTL_U64(...)		struct fb_nothing
typedef uint16_t __le16;
typedef uint32_t __le32;
typedef uint64_t __le64;
#define BITS_PER_LONG		64
#define BIT_WORD(n)		((n) / 64)
#define test_and_set_bit(n, p)	((__atomic_fetch_or((volatile unsigned long *)(p) + (n) / 64, 1UL << ((n) & 63), __ATOMIC_SEQ_CST) >> ((n) & 63) & 1) != 0)
#define test_and_clear_bit(n, p) ((__atomic_fetch_and((volatile unsigned long *)(p) + (n) / 64, ~(1UL << ((n) & 63)), __ATOMIC_SEQ_CST) >> ((n) & 63) & 1) != 0)
#ifndef FB_OWN_BITS
static __inline int find_first_bit(const unsigned long *p, int n) { int i; for (i = 0; i < n; i++) if (p[i / 64] >> (i & 63) & 1) break; return (i); }
static __inline int find_first_zero_bit(const unsigned long *p, int n) { int i; for (i = 0; i < n; i++) if ((p[i / 64] >> (i & 63) & 1) == 0) break; return (i); }
#endif
static __inline int bitmap_weight(const unsigned long *p, int n) { int i, c = 0; for (i = 0; i < n; i++) c += p[i / 64] >> (i & 63) & 1; return (c); }
/* (a driver that gets none takes the card's own address, which the stack has too) */
#define if_gettype(i)		IFT_ETHER
#define if_getifaddr(i)		((const struct ifaddr *)NULL)

#define getbinuptime(b)		do { uint64_t _u = freetnu_uptime_us(); (b)->sec = _u / 1000000; (b)->frac = (_u % 1000000) * (~0UL / 1000000); } while (0)

#define SYSCTL_ADD_OID(...)	(&fb_oid)
#define SYSCTL_ADD_UAUTO(...)	(&fb_oid)
#define CTLFLAG_NEEDGIANT	0
#undef CTLTYPE_U64
#define CTLTYPE_U64		0
#define sbuf_new_for_sysctl(...) NULL		/* (nobody asks for them) */
#define sbuf_printf(...)	do { } while (0)
#define sbuf_finish(s)		0
#define sbuf_delete(s)		do { } while (0)
#define isdigit(c)		((c) >= '0' && (c) <= '9')
#define isxdigit(c)		(isdigit(c) || ((c) | 0x20) >= 'a' && ((c) | 0x20) <= 'f')
#define toupper(c)		((c) >= 'a' && (c) <= 'z' ? (c) - 0x20 : (c))
#define tolower(c)		((c) >= 'A' && (c) <= 'Z' ? (c) + 0x20 : (c))
#define timevalsub(a, b)	timersub(a, b, a)
#define timevalcmp(a, b, op)	timercmp(a, b, op)
#define device_set_softc(d, s)	do { (d)->softc = (s); (d)->freesoftc = 0; } while (0)
#define EDOOFUS			EINVAL
#define nmbclusters		65536
#define mbufq_empty(q)		ml_empty(q)
static __inline struct mbuf *fb_drbr_dequeue_cond(struct fb_ring *r, int (*f)(struct mbuf *, void *), void *a) { struct mbuf *m = fb_ring_peek(r); if (m == NULL || (*f)(m, a) == 0) return (NULL); fb_ring_advance(r); return (m); }
#define drbr_dequeue_cond(i, r, f, a) fb_drbr_dequeue_cond(r, f, a)

#define TUNABLE_STR(n, v, l)	struct fb_nothing
#define TUNABLE_LONG(n, v)	struct fb_nothing
#define TUNABLE_ULONG(n, v)	struct fb_nothing
#define TUNABLE_QUAD(n, v)	struct fb_nothing
#define HD_OMIT_CHARS		0
#define hexdump(p, n, h, f)	do { } while (0)
#define crc32(p, n)		fb_crc32(p, n)
static __inline uint32_t fb_crc32(const void *p, size_t n) { const uint8_t *b = p; uint32_t c = ~0U; int k; while (n-- > 0) for (c ^= *b++, k = 0; k < 8; k++) c = c >> 1 ^ (c & 1 ? 0xedb88320 : 0); return (~c); }

/* ---- what cxgbe asks for besides ---- */
#undef rw_init
#undef rw_destroy
#define rwlock			fb_lk
#define rw_init(l, n)		fb_lock_init(l, n, 0)
#define rw_destroy(l)		fb_lock_destroy(l)
#define rw_initialized(l)	((l)->ready)
#define rw_wlock(l)		fb_lock(l)
#define rw_wunlock(l)		fb_unlock(l)
#define rw_rlock(l)		fb_slock(l)
#define rw_runlock(l)		fb_anyunlock(l)
#define rw_try_upgrade(l)	0		/* (who asked lets go of it, and takes it anew) */
#define rw_downgrade(l)		do { } while (0) /* (stays with who has it: rw_runlock() knows) */
#define rw_assert(l, w)		do { } while (0)
#define RA_LOCKED		0
#define RA_RLOCKED		0
#define RA_WLOCKED		0

#define atomic_fcmpset_64(p, o, n) __atomic_compare_exchange_n(p, o, n, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)
#define atomic_fcmpset_acq_64(p, o, n) atomic_fcmpset_64(p, o, n)
#define atomic_fcmpset_rel_64(p, o, n) atomic_fcmpset_64(p, o, n)
#define atomic_cmpset_acq_64(p, o, n) FB_CAS(p, o, n)
#define atomic_testandset_int(p, b) ((__atomic_fetch_or(p, 1U << (b), __ATOMIC_SEQ_CST) >> (b) & 1) != 0)
#define atomic_testandclear_int(p, b) ((__atomic_fetch_and(p, ~(1U << (b)), __ATOMIC_SEQ_CST) >> (b) & 1) != 0)
#define refcount_init(p, n)	FB_PUT(p, n)
typedef uint32_t		seqc_t;
#define seqc_write_begin(p)	((void)__atomic_add_fetch(p, 1, __ATOMIC_SEQ_CST))
#define seqc_write_end(p)	((void)__atomic_add_fetch(p, 1, __ATOMIC_SEQ_CST))
static __inline seqc_t fb_seqc_read(const seqc_t *p) { seqc_t n; while ((n = __atomic_load_n(p, __ATOMIC_SEQ_CST)) & 1) __asm__ volatile("" ::: "memory"); return (n); }
#define seqc_read(p)		fb_seqc_read(p)
#define seqc_consistent(p, n)	(__atomic_load_n(p, __ATOMIC_SEQ_CST) == (n))
#define cv_wait_sig(c, m)	fb_sleep(c, m, "fbcv", 0)

/* pieces of one size that cards write to, each in one run of memory */
#define uma_zone_t		struct fb_zone *
#define uma_zalloc(z, f)	fb_zone_get(z)
#define uma_zfree(z, p)		fb_zone_put(z, p)
#define m_getzone(n)		fb_zone_of(n)
#define m_gettype(n)		(n)
#define m_cljset(m, p, t)	fb_zone_mbuf(m, p, fb_zone_of(t))
/* (the function that is called counts by itself: once for each packet that goes) */
#define m_extaddref(m, p, n, c, f, a1, a2) (FB_ADD(c, 1), fb_mextref(m, p, n, f, a1))
#define kmsan_mark(p, n, s)	do { } while (0)
struct sglist { struct sglist_seg *sg_segs; u_int sg_refs; u_short sg_nseg, sg_maxseg; };
static __inline struct sglist *sglist_alloc(int n, int f) { struct sglist *g = fb_malloc(sizeof(*g) + n * sizeof(struct sglist_seg), (f) | M_ZERO); if (g != NULL) { g->sg_segs = (struct sglist_seg *)(g + 1); g->sg_maxseg = n; } return (g); }
#define sglist_free(g)		fb_free(g)
#define sglist_reset(g)		((g)->sg_nseg = 0)
#define sglist_count(p, n)	fb_sglist_add(NULL, 0, 0x7fff, p, n)
static __inline int sglist_append_mbuf(struct sglist *g, struct mbuf *m) { int n; for (; m != NULL; m = m->m_next) if (m->m_len > 0) { if ((n = fb_sglist_add(g->sg_segs, g->sg_nseg, g->sg_maxseg, m->m_data, m->m_len)) < 0) return (EFBIG); g->sg_nseg = n; } return (0); }

#define vmem_t			struct fb_vmem
#define vmem_addr_t		uint64_t
#define VMEM_ADDR_MIN		0
#define VMEM_ADDR_MAX		(~0UL)
#define M_FIRSTFIT		0
#define vmem_create(...)	((struct fb_vmem *)NULL)	/* (for keys and memory of offloads: nobody has any) */
#define vmem_destroy(v)		do { } while (0)
#define vmem_xalloc(...)	ENOMEM
#define vmem_xfree(...)		do { } while (0)
#define vmem_alloc(...)		ENOMEM
#define vmem_free(...)		do { } while (0)

#define HASH_WAITOK		1
#define HASH_NOWAIT		2
#undef hashinit
#define hashinit(n, t, m)	fb_hashinit(n, m, M_WAITOK)
#define hashinit_flags(n, t, m, f) fb_hashinit(n, m, (f) & HASH_NOWAIT ? M_NOWAIT : M_WAITOK)
#define hashdestroy(p, t, m)	fb_free(p)
static __inline void *fb_hashinit(int n, u_long *mask, int f) { u_long k = 1; while (k * 2 <= (u_long)n) k *= 2; *mask = k - 1; return (fb_malloc(k * sizeof(void *), f | M_ZERO)); }
#define FNV1_32_INIT		((uint32_t)33554467UL)
#define fnv_32_buf(p, n, h)	fb_fnv_32(p, n, h)
static __inline uint32_t fb_fnv_32(const void *p, size_t n, uint32_t h) { const uint8_t *b = p; while (n-- > 0) { h *= 0x01000193UL; h ^= *b++; } return (h); }
#define isspace(c)		((c) == ' ' || (c) >= '\t' && (c) <= '\r')
#define order_base_2(x)		(flsl((unsigned long)(x) - 1))
#define qsort(p, n, s, f)	fb_sort(p, n, s, f)
static __inline void fb_sort(void *p, size_t n, size_t s, int (*f)(const void *, const void *)) { uint8_t *a = p, t; size_t i, j, k; for (i = 1; i < n; i++) for (j = i; j > 0 && (*f)(a + (j - 1) * s, a + j * s) > 0; j--) for (k = 0; k < s; k++) t = a[(j - 1) * s + k], a[(j - 1) * s + k] = a[j * s + k], a[j * s + k] = t; }
#ifndef __offsetof
#define __offsetof(t, f)	__builtin_offsetof(t, f)
#endif

#define CSUM_INNER_IP		0
#define CSUM_INNER_IP_UDP	0
#define CSUM_INNER_IP_TCP	0
#define CSUM_INNER_IP_TSO	0
#define CSUM_INNER_IP6_UDP	0
#define CSUM_INNER_IP6_TCP	0
#define CSUM_INNER_IP6_TSO	0
#define CSUM_INNER_L3_CALC	0
#define CSUM_INNER_L3_VALID	0
#define CSUM_INNER_L4_CALC	0
#define CSUM_INNER_L4_VALID	0
#define M_HASHTYPE_SETINNER(m)	do { } while (0)
#define rcv_tstmp		ph_timestamp
#define M_TSTMP			0
#define CURVNET_SET_QUIET(v)	do { } while (0)
#define VM_GUEST_NO		0

/* filters before the stack, interfaces made by hand, hints from files: none */
struct pfil_head_args { int pa_version, pa_flags, pa_type; const char *pa_headname; };
#define pfil_head_t		void *
#define PFIL_VERSION		0
#define PFIL_IN			0
#define PFIL_TYPE_ETHERNET	0
#define PFIL_HOOKED_IN(p)	0
#define PFIL_DROPPED		1
#define PFIL_CONSUMED		2
#define PFIL_REALLOCED		3
#define pfil_head_register(a)	((void)(a), NULL)
#define pfil_head_unregister(p)	do { } while (0)
#define pfil_mem_in(...)	0
#define if_clone_advanced(...)	NULL
#define if_clone_detach(c)	do { } while (0)
#define if_setdname(i, n)	do { } while (0)
#define resource_find_dev(...)	ENOENT
#define resource_long_value(...) ENOENT
#define bus_identify_children(d) do { } while (0)
#define device_delete_children(d) fb_detach_children(d)
#define pci_find_dbsf(d, b, s, f) ((fb_device_t)NULL)
struct make_dev_args { void *mda_devsw, *mda_si_drv1; int mda_uid, mda_gid, mda_mode, mda_flags; };
#define make_dev_args_init(a)	memset(a, 0, sizeof(*(a)))
#define make_dev_s(a, d, ...)	(*(d) = NULL, 0)
#define SYSCTL_COUNTER_U64(...)	struct fb_nothing
#define sysctl_remove_oid(...)	0
#define sbuf_new(...)		((struct sbuf *)NULL)
#define sbuf_new_auto()		((struct sbuf *)NULL)
#define sbuf_data(s)		""
#define sbuf_trim(s)		0
#define sbuf_len(s)		0
struct bpf_insn { uint16_t code; uint8_t jt, jf; uint32_t k; };
struct bpf_program { u_int bf_len; struct bpf_insn *bf_insns; };
enum cpu_sets { INTR_CPUS };
struct fb_nothing_tag { int none; };
#define T4_ATTACH_CHILD(d)	0
#define T4_DETACH_CHILD(d)	0
#define bpf_validate(p, n)	0
#define callout_reset_sbt_curcpu(c, s, p, f, a, g) callout_reset_sbt(c, s, p, f, a, g)
#define C_DIRECT_EXEC		0
#if defined(__amd64__)
#define cpu_clflush_line_size	64
#define get_cyclecount()	freetnu_uptime_us()
#define CPU_VENDOR_INTEL	0x756e6547
#define cpu_vendor_id		fb_cpu_vendor()
static __inline uint32_t fb_cpu_vendor(void) { uint32_t a = 0, b, c = 0, d; __asm__("cpuid" : "+a" (a), "=b" (b), "+c" (c), "=d" (d)); return (b); }
#else
#define get_cyclecount()	freetnu_uptime_us()
#endif

/* ---- what iflib's drivers (enic, axgbe) ask for besides ---- */

typedef struct fb_nothing_tag nvlist_t;
#define bus_alloc_resources(d, s, r) fb_alloc_resources(d, s, r)
#define bus_release_resources(d, s, r) fb_release_resources(d, s, r)
#define IFCOUNTERS		12
#define PRI_USER		0
#define kern_yield(p)		yield()
#undef CPU_COUNT
#define CPU_COUNT(s)		1
#define CPU_COPY(a, b)		(*(b) = *(a))
#define kern_getenv(n)		((char *)NULL)
#define kern_setenv(n, v)	0
#define freeenv(v)		do { } while (0)
#define arc4rand(p, n, again)	arc4random_buf(p, n)
#define bit_alloc(n, t, f)	malloc(bitstr_size(n), t, f)
#define bit_foreach(a, n, i)	for ((i) = 0; (i) < (n); (i)++) if (bit_test(a, i))

#endif
