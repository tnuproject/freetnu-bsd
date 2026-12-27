/*
 * RCU, small: who reads is counted, and who waits does so until a moment
 * when nobody reads (core/kpi.c).
 */
#ifndef _LINUX_RCUPDATE_H
#define _LINUX_RCUPDATE_H

#include <sys/atomic.h>
#include <linux/list.h>
#include <linux/compiler.h>

extern volatile unsigned int lx_rcu_readers;
void	synchronize_rcu(void);
void	lx_kfree_rcu(void *);
struct rcu_head { struct rcu_head *next; void (*func)(struct rcu_head *); };
void	call_rcu(struct rcu_head *, void (*)(struct rcu_head *));
void	rcu_barrier(void);

#define __rcu
static inline void rcu_read_lock(void) { atomic_inc_int(&lx_rcu_readers); membar_sync(); }
static inline void rcu_read_unlock(void) { membar_sync(); atomic_dec_int(&lx_rcu_readers); }
#define rcu_read_lock_bh()		rcu_read_lock()
#define rcu_read_unlock_bh()		rcu_read_unlock()
#define rcu_read_lock_held()		1
#define rcu_read_lock_any_held()	1
#define rcu_dereference(p)		READ_ONCE(p)
#define rcu_dereference_bh(p)		READ_ONCE(p)
#define rcu_dereference_raw(p)		READ_ONCE(p)
#define rcu_dereference_protected(p, c)	(p)
#define rcu_dereference_check(p, c)	READ_ONCE(p)
#define rcu_dereference_rtnl(p)		(p)
#define rcu_access_pointer(p)		READ_ONCE(p)
#define rcu_assign_pointer(p, v)	do { membar_producer(); WRITE_ONCE(p, v); } while (0)
#define RCU_INIT_POINTER(p, v)		WRITE_ONCE(p, v)
#define RCU_LOCKDEP_WARN(c, s)		do { } while (0)
#define rcu_replace_pointer(rp, p, c)	({ typeof(rp) o_ = (rp); rcu_assign_pointer(rp, p); o_; })
#define kfree_rcu(p, f)			lx_kfree_rcu(p)
#define kfree_rcu_mightsleep(p)		lx_kfree_rcu(p)
#define synchronize_rcu_expedited()	synchronize_rcu()
#define init_rcu_head(h)		do { } while (0)
#define destroy_rcu_head(h)		do { } while (0)

typedef int class_rcu_t;
static inline int class_rcu_constructor(void) { rcu_read_lock(); return (1); }
static inline void class_rcu_destructor(int *p) { rcu_read_unlock(); }

#endif
