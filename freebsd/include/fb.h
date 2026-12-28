/*
 * What a network driver of FreeBSD's sees of a kernel: FreeBSD's names over
 * OpenBSD's (../../sys and the like), as far as the drivers in ../dev use
 * them. Every file of them reads this first; the headers that they include
 * are empty (tools/mkwlan.py makes them), since all is here.
 *
 * The files in ../core define FB_CORE: they see OpenBSD's names, and the
 * fb_ ones that FreeBSD's are made of.
 */
#ifndef _FB_H_
#define _FB_H_

#define FB_INSIDE
#include <sys/param.h>
#include <sys/systm.h>
#include <sys/kernel.h>
#include <sys/proc.h>
#include <sys/malloc.h>
#include <sys/mbuf.h>
#include <sys/device.h>
#include <sys/errno.h>
#include <sys/endian.h>
#include <sys/mutex.h>
#include <sys/rwlock.h>
#include <sys/task.h>
#include <sys/timeout.h>
#include <sys/queue.h>
#include <sys/tree.h>
#include <sys/time.h>
#include <sys/socket.h>
#include <sys/sockio.h>
#include <sys/ioctl.h>
#include <sys/kthread.h>
#include <sys/limits.h>
#include <sys/atomic.h>
#include <sys/syslog.h>
#include <sys/stdint.h>
#include <sys/stdarg.h>
#include <machine/bus.h>
#include <machine/cpufunc.h>
#include <net/if.h>
#include <net/if_var.h>
#include <net/if_dl.h>
#include <net/if_media.h>
#include <net/if_arp.h>
#include <net/if_types.h>
#include <net/ethertypes.h>
#include <netinet/in.h>
#include <netinet/ip.h>
#include <netinet/ip6.h>
#include <netinet/tcp.h>
#include <netinet/udp.h>
#include <netinet/if_ether.h>
#include <dev/pci/pcireg.h>
#include <dev/pci/pcivar.h>
#include <dev/mii/mii.h>
#undef FB_INSIDE

typedef _Bool fb_bool;
typedef struct fb_device *fb_device_t;
typedef struct fb_if *fb_if_t;
typedef struct fb_dma_tag *fb_dma_tag_t;
typedef struct fb_dma_map *fb_dma_map_t;

/* ---- locks: everything of a driver runs in threads, so all but MTX_SPIN may sleep ---- */

struct fb_lk {
	struct rwlock	 rw;
	struct mutex	 mx;
	struct proc	*owner;
	int		 depth, kind, ready;
};
#define FB_SPIN		1
#define FB_RECURSE	4
void	fb_lock_init(struct fb_lk *, const char *, int);
void	fb_lock_destroy(struct fb_lk *);
void	fb_lock(struct fb_lk *);
void	fb_unlock(struct fb_lk *);
int	fb_trylock(struct fb_lk *);
void	fb_slock(struct fb_lk *);
void	fb_sunlock(struct fb_lk *);
void	fb_anyunlock(struct fb_lk *);
int	fb_owned(const struct fb_lk *);
/* ticks: 0 for ever; EWOULDBLOCK when they are over */
int	fb_sleep(const volatile void *, struct fb_lk *, const char *, int);
void	fb_delay(int us);

/* ---- timers and queues of tasks ---- */

struct fb_taskq;
struct fb_task {
	TAILQ_ENTRY(fb_task) link;
	void		(*fn)(void *, int);
	void		*ctx;
	int		 pending;
};
struct fb_taskq *fb_taskq_create(const char *);
int	fb_taskq_threads(struct fb_taskq **, int, const char *, ...);
void	fb_taskq_free(struct fb_taskq *);
int	fb_enqueue(struct fb_taskq *, struct fb_task *);
int	fb_cancel(struct fb_taskq *, struct fb_task *, u_int *);
void	fb_drain(struct fb_taskq *, struct fb_task *);
void	fb_drain_all(struct fb_taskq *);
void	fb_taskq_block(struct fb_taskq *, int);
int	fb_taskq_member(struct fb_taskq *);
extern struct fb_taskq *fb_taskq_thread;

struct fb_callout {
	struct timeout	 to;
	struct fb_task	 task;
	void		(*fn)(void *);
	void		*arg;
	struct fb_lk	*lock;
	int		 ready, pending, active, unlocks, again;
	int		 c_cpu;			/* (what a driver would like) */
};
void	fb_callout_init(struct fb_callout *, struct fb_lk *, int);
int	fb_callout_reset(struct fb_callout *, int, void (*)(void *), void *);
int	fb_callout_stop(struct fb_callout *, int drain);
struct fb_timeout_task { struct fb_task t; struct fb_taskq *q; struct timeout to; int waits, ready; };
void	fb_timeout_task_init(struct fb_taskq *, struct fb_timeout_task *, void (*)(void *, int), void *);
int	fb_enqueue_timeout(struct fb_taskq *, struct fb_timeout_task *, int);
int	fb_cancel_timeout(struct fb_taskq *, struct fb_timeout_task *, u_int *);
void	fb_drain_timeout(struct fb_taskq *, struct fb_timeout_task *);
struct fb_sema { struct mutex mx; int n; };
void	fb_sema_init(struct fb_sema *, int);
void	fb_sema_post(struct fb_sema *);
int	fb_sema_wait(struct fb_sema *, int);	/* ticks as with fb_sleep() */
int	fb_thread(void (*)(void *), void *, const char *);

/* ---- memory for the card ---- */

struct fb_dma_tag {
	bus_dma_tag_t	 dmat;
	uint64_t	 align, boundary, low;
	uint64_t	 maxsize, maxseg;
	int		 nseg;
};
struct fb_dma_map {
	bus_dmamap_t	 m;
	bus_dma_segment_t seg;
	caddr_t		 va;
	uint64_t	 size;
	int		 loaded;
};
typedef void fb_dma_cb(void *, bus_dma_segment_t *, int, int);
typedef void fb_dma_cb2(void *, bus_dma_segment_t *, int, uint64_t, int);
int	fb_dma_tag_create(struct fb_dma_tag *, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, struct fb_dma_tag **);
int	fb_dma_tag_destroy(struct fb_dma_tag *);
int	fb_dmamap_create(struct fb_dma_tag *, int, struct fb_dma_map **);
int	fb_dmamap_destroy(struct fb_dma_tag *, struct fb_dma_map *);
int	fb_dmamem_alloc(struct fb_dma_tag *, void **, int, struct fb_dma_map **);
void	fb_dmamem_free(struct fb_dma_tag *, void *, struct fb_dma_map *);
int	fb_dmamap_load(struct fb_dma_tag *, struct fb_dma_map *, void *, uint64_t, fb_dma_cb *, void *, int);
int	fb_dmamap_load_mbuf(struct fb_dma_tag *, struct fb_dma_map *, struct mbuf *, fb_dma_cb2 *, void *, int);
int	fb_dmamap_load_mbuf_sg(struct fb_dma_tag *, struct fb_dma_map *, struct mbuf *, bus_dma_segment_t *, int *, int);
void	fb_dmamap_unload(struct fb_dma_tag *, struct fb_dma_map *);
void	fb_dmamap_sync(struct fb_dma_tag *, struct fb_dma_map *, int);
uint64_t fb_vtophys(const void *);

/* where memory is for a card, piece by piece */
struct sglist_seg { uint64_t ss_paddr; size_t ss_len; };
int	fb_sglist_add(struct sglist_seg *, int have, int max, const void *p, size_t n);

/* pieces of one size, each in one run of memory; those that come back wait for the next */
struct fb_zone { struct mutex mx; int size, have, ready; void *free; };
struct fb_zone *fb_zone_of(int size);
void	*fb_zone_get(struct fb_zone *);
void	fb_zone_put(struct fb_zone *, void *);
void	fb_zone_mbuf(struct mbuf *, void *, struct fb_zone *);
void	fb_mextref(struct mbuf *, void *, u_int, void (*)(struct mbuf *), void *);

/* ---- devices ---- */

struct fb_method { const char *name; void *fn; };
struct fb_driver { const char *name; const struct fb_method *methods; size_t size; const void *base; };
typedef int fb_event(void *, int, void *);
struct fb_module { const char *name, *bus; struct fb_driver *driver; fb_event *event; };
/* what FreeBSD's kernel calls as it starts: with event() for a module, with fn() for a SYSINIT; `when' is before (0) or after the cards */
struct fb_init { fb_event *event; void (*fn)(void *); void *arg; int when; };
extern const struct fb_init *const fb_inits[];
#define FB_VECTORS	33
#define FB_RESOURCES	48
struct fb_res {
	fb_device_t	 dev;
	int		 type, rid, used;
	bus_space_tag_t	 t;
	bus_space_handle_t h;
	bus_addr_t	 start;
	bus_size_t	 size;
	uint64_t	 at;			/* of memory: where it is */
};
struct fb_device {
	struct device	 dv;			/* OpenBSD's: first */
	struct pci_attach_args pa;
	const struct fb_module *mod;
	void		*softc, *ivars;
	char		 desc[96], name[16];
	int		 unit, attached, freesoftc, msi, vectors;
	fb_device_t	 parent, children, next;
	struct fb_res	*res;			/* of the card itself, not of its children */
	struct fb_dma_tag root;
	uint32_t	 state[24]; int saved;
};
extern const struct fb_module *const fb_modules[];
extern const char fb_family[];
void	*fb_softc_of(const char *, int);	/* devclass_get_softc() */
void	fb_firmware_add(const char *, const void *, size_t);
const void *fb_firmware_here(const char *, size_t *);
void	*fb_method(fb_device_t, const char *);
int	fb_start(void);
fb_device_t fb_add_child(fb_device_t, const char *, int);
int	fb_attach_children(fb_device_t);
int	fb_detach_children(fb_device_t);
int	fb_delete_child(fb_device_t, fb_device_t);
int	fb_get_children(fb_device_t, fb_device_t **, int *);
void	fb_set_desc(fb_device_t, const char *, ...) __attribute__((__format__(__kprintf__, 2, 3)));
int	fb_printf(fb_device_t, const char *, ...) __attribute__((__format__(__kprintf__, 2, 3)));
struct fb_res *fb_alloc_res(fb_device_t, int, int *, u_long, u_long, u_long, u_int);
int	fb_release_res(fb_device_t, int, int, struct fb_res *);
struct resource_spec { int type, rid, flags; };
int	fb_alloc_resources(fb_device_t, const struct resource_spec *, struct fb_res **);
void	fb_release_resources(fb_device_t, const struct resource_spec *, struct fb_res **);
u_long	fb_res_size(fb_device_t, int, int);
u_long	fb_res_start(fb_device_t, int, int);
int	fb_setup_intr(fb_device_t, struct fb_res *, int, int (*)(void *), void (*)(void *), void *, void **);
int	fb_teardown_intr(fb_device_t, struct fb_res *, void *);
uint32_t fb_pci_read(fb_device_t, int, int);
void	fb_pci_write(fb_device_t, int, uint32_t, int);
int	fb_pci_cap(fb_device_t, int, int *);
int	fb_pci_extcap(fb_device_t, int, int *);
int	fb_pci_vectors(fb_device_t, int msix);
int	fb_pci_alloc(fb_device_t, int msix, int *);
int	fb_pci_release(fb_device_t);
int	fb_pci_where(fb_device_t, int what);	/* 0 bus, 1 device, 2 function */
void	fb_pci_save(fb_device_t, int restore);
int	fb_pci_flr(fb_device_t);
int	fb_pci_root_clear(fb_device_t, int reg, int bits); /* in the express capability of the port that it hangs on; -1: not found */
int	fb_pci_msix_bar(fb_device_t, int pba);

/* ---- interfaces ---- */

struct fb_if {
	struct arpcom	 ac;			/* OpenBSD's, with its struct ifnet: first */
	void		*softc;
	fb_device_t	 dev;
	int		 drv_flags, attached, unit;
	int		 capabilities, capenable;
	uint64_t	 hwassist;
	void		(*init)(void *);
	int		(*ioctl)(fb_if_t, u_long, caddr_t);
	void		(*start)(fb_if_t);
	int		(*transmit)(fb_if_t, struct mbuf *);
	void		(*qflush)(fb_if_t);
	uint64_t	(*counter)(fb_if_t, int);
	struct mbuf_list sendq;
	struct fb_taskq	*txq;
	struct fb_task	 txt;
	int		 sendmax;
	uint64_t	 cnt[12];
};
fb_if_t	fb_if_alloc(void);
void	fb_if_free(fb_if_t);
void	fb_if_attach(fb_if_t, const uint8_t *);
void	fb_if_detach(fb_if_t);
void	fb_if_name(fb_if_t, const char *, int);
void	fb_if_input(fb_if_t, struct mbuf *);
int	fb_if_ioctl(fb_if_t, u_long, caddr_t);	/* ether_ioctl() */
void	fb_if_link(fb_if_t, int);
struct mbuf *fb_if_dequeue(fb_if_t);
void	fb_if_prepend(fb_if_t, struct mbuf *);
u_int	fb_if_foreach_multi(fb_if_t, u_int (*)(void *, struct sockaddr_dl *, u_int), void *);
int	fb_if_nmulti(fb_if_t);
u_int	fb_if_foreach_uni(fb_if_t, u_int (*)(void *, struct sockaddr_dl *, u_int), void *);
int	fb_if_caps(int);
void	fb_if_running(fb_if_t);			/* drv_flags is another */
void	fb_if_kick(fb_if_t);
void	fb_if_count(fb_if_t, int, int64_t);
struct mbuf *fb_getjcl(int how, int flags, int size, int pkt);
struct mbuf *fb_defrag(struct mbuf *, int);
struct mbuf *fb_collapse(struct mbuf *, int, int);
int	fb_append(struct mbuf *, int, const void *);
struct ifmediareq;

struct fb_ring { struct mutex mx; int size, head, tail; uint64_t br_drops; void *slot[0]; };
struct fb_ring *fb_ring_alloc(int);
int	fb_ring_put(struct fb_ring *, void *);
void	*fb_ring_get(struct fb_ring *);
void	*fb_ring_peek(struct fb_ring *);
int	fb_ring_count(struct fb_ring *);
void	fb_ring_putback(struct fb_ring *, void *);
void	fb_ring_advance(struct fb_ring *);
void	fb_ring_free(struct fb_ring *);

uint64_t fb_uptime_sbt(void);
void	*fb_malloc(size_t, int);
void	*fb_realloc(void *, size_t, int);
void	fb_free(void *);
void	*fb_contigmalloc(size_t, int, uint64_t low, uint64_t high, u_long align, uint64_t boundary);
void	fb_contigfree(void *, size_t);
const uint8_t *fb_firmware(const char *, size_t *);

#ifndef FB_CORE
#include "names.h"
#endif
#endif
