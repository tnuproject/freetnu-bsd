/*
 * What drivers written for FreeBSD's iflib stand on: rings, buffers and
 * interrupts of a card, as net/iflib.h promises them. This is ours, and
 * smaller than FreeBSD's: one queue each way (one processor at a time runs the
 * kernel here), no TSO, LRO or netmap, and all that a driver gives to be
 * called, its filters too, runs in threads.
 */
#include <sys/param.h>
#include <sys/bus.h>
#include <sys/kernel.h>
#include <sys/malloc.h>
#include <sys/mbuf.h>
#include <sys/module.h>
#include <sys/rman.h>
#include <sys/sx.h>
#include <net/if.h>
#include <net/if_var.h>
#include <net/if_media.h>
#include <net/ethernet.h>
#include <dev/pci/pcivar.h>
#include <net/iflib.h>

#define QUEUES		8		/* the rings of one queue: commands, completions, free buffers */
#define MAXSEGS		64
#define BATCH		32		/* buffers that are given to the card at once */
#define BUDGET		256		/* packets before others have their turn */

struct ring {
	struct iflib_dma_info di[QUEUES];
};

struct freelist {
	caddr_t		*cl;		/* the buffer that each descriptor has */
	int		 size, pidx, cidx, credits, bufsize;
	uma_zone_t	 zone;
};

struct iflib_ctx {
	device_t	 dev;
	void		*softc;
	if_shared_ctx_t	 sctx;
	struct if_softc_ctx scctx;
	if_t		 ifp;
	struct ifmedia	 media, *mediap;
	uint8_t		 mac[ETHER_ADDR_LEN];
	struct sx	 lock;		/* of what goes up and down */
	int		 detaching, flags, asked;

	struct mtx	 txlock;
	struct ring	 tx;
	struct mbuf	**txm;		/* by the last descriptor of each packet */
	int		 txsize, txpidx, txcidx, txused;
	struct callout	 timer;

	struct mtx	 rxlock;
	struct ring	 rx;
	struct freelist	 fl[QUEUES];
	int		 cqidx;
	struct if_rxd_frag frags[IFLIB_MAX_RX_SEGS];

	struct isr	*legacy;
	struct if_irq	 irq;
	struct task	 admin, reset;
};

struct isr {
	if_ctx_t	 ctx;
	driver_filter_t	*filter;
	void		*arg;
	iflib_intr_type_t type;
};

static void	 iflib_start(if_t);

/* The driver's own function of that name, NULL if it has none. */
static void *
ifdi(if_ctx_t ctx, const char *name)
{
	const struct fb_method *m;

	for (m = ctx->sctx->isc_driver->methods; m->name != NULL; m++)
		if (strcmp(m->name, name) == 0)
			return (m->fn);
	return (NULL);
}
#define IFDI(ctx, name, ...) do {					\
	void (*_f)(if_ctx_t, ...) = ifdi(ctx, "ifdi_" name);		\
	if (_f != NULL)							\
		(*_f)(ctx, ##__VA_ARGS__);				\
} while (0)
/* (int functions: 0 if there is none) */
#define IFDI_INT(ctx, name, ...) ({					\
	int (*_f)(if_ctx_t, ...) = ifdi(ctx, "ifdi_" name);		\
	_f != NULL ? (*_f)(ctx, ##__VA_ARGS__) : 0;			\
})

void *iflib_get_softc(if_ctx_t c) { return (c->softc); }
device_t iflib_get_dev(if_ctx_t c) { return (c->dev); }
if_t iflib_get_ifp(if_ctx_t c) { return (c->ifp); }
struct ifmedia *iflib_get_media(if_ctx_t c) { return (c->mediap); }
if_softc_ctx_t iflib_get_softc_ctx(if_ctx_t c) { return (&c->scctx); }
if_shared_ctx_t iflib_get_sctx(if_ctx_t c) { return (c->sctx); }
void iflib_set_mac(if_ctx_t c, uint8_t mac[ETHER_ADDR_LEN]) { memcpy(c->mac, mac, ETHER_ADDR_LEN); }
uint8_t iflib_in_detach(if_ctx_t c) { return (c->detaching); }
struct sx *iflib_ctx_lock_get(if_ctx_t c) { return (&c->lock); }
uint32_t iflib_get_rx_mbuf_sz(if_ctx_t c) { return (c->scctx.isc_max_frame_size <= MCLBYTES ? MCLBYTES : MJUMPAGESIZE); }

/* ---- memory ---- */

int
iflib_dma_alloc_align(if_ctx_t ctx, int size, int align, iflib_dma_info_t dma, int flags)
{
	memset(dma, 0, sizeof(*dma));
	dma->idi_vaddr = contigmalloc(size, M_DEVBUF, M_NOWAIT | M_ZERO, 0, ~0UL, max(align, PAGE_SIZE), 0);
	if (dma->idi_vaddr == NULL)
		return (ENOMEM);
	dma->idi_paddr = fb_vtophys(dma->idi_vaddr);
	dma->idi_size = size;
	return (0);
}

int
iflib_dma_alloc(if_ctx_t ctx, int size, iflib_dma_info_t dma, int flags)
{
	return (iflib_dma_alloc_align(ctx, size, ctx->sctx->isc_q_align, dma, flags));
}

void
iflib_dma_free(iflib_dma_info_t dma)
{
	if (dma->idi_vaddr != NULL)
		contigfree(dma->idi_vaddr, dma->idi_size, M_DEVBUF);
	memset(dma, 0, sizeof(*dma));
}

/* ---- receiving ---- */

static void
refill(if_ctx_t ctx, struct freelist *fl)
{
	struct if_rxd_update u;
	uint64_t pa[BATCH];
	qidx_t idx[BATCH];
	int room = fl->size - fl->credits - 1, n, given = 0;

	while (room > 0) {
		for (n = 0; n < BATCH && n < room; n++) {
			int i = (fl->pidx + n) % fl->size;

			if (fl->cl[i] != NULL || (fl->cl[i] = uma_zalloc(fl->zone, M_NOWAIT)) == NULL)
				break;
			pa[n] = fb_vtophys(fl->cl[i]);
			idx[n] = i;
		}
		if (n == 0)
			break;
		memset(&u, 0, sizeof(u));
		u.iru_paddrs = pa;
		u.iru_idxs = idx;
		u.iru_pidx = fl->pidx;
		u.iru_count = n;
		u.iru_buf_size = fl->bufsize;
		u.iru_flidx = fl - ctx->fl;
		(*ctx->scctx.isc_txrx->ift_rxd_refill)(ctx->softc, &u);
		fl->pidx = (fl->pidx + n) % fl->size;
		fl->credits += n;
		room -= n;
		given += n;
	}
	/* the last one that has a buffer */
	if (given > 0)
		(*ctx->scctx.isc_txrx->ift_rxd_flush)(ctx->softc, 0, fl - ctx->fl, (fl->pidx + fl->size - 1) % fl->size);
}

/* A packet out of the pieces that the driver found: small ones are copied. */
static struct mbuf *
assemble(if_ctx_t ctx, struct if_rxd_info *ri)
{
	struct mbuf *top = NULL, **next = &top, *m;
	struct freelist *fl;
	caddr_t cl;
	int i, idx, len, pad = ri->iri_pad, bad = 0, total = 0;

	for (i = 0; i < ri->iri_nfrags; i++) {
		fl = &ctx->fl[ri->iri_frags[i].irf_flid];
		idx = ri->iri_frags[i].irf_idx;
		len = ri->iri_frags[i].irf_len;
		if (idx >= fl->size || (cl = fl->cl[idx]) == NULL) {
			bad = 1;
			continue;
		}
		fl->cl[idx] = NULL;
		fl->cidx = (idx + 1) % fl->size;
		fl->credits--;
		if (len <= pad || len > fl->bufsize || bad) {
			bad |= len > fl->bufsize;
			uma_zfree(fl->zone, cl);
			continue;
		}
		m = top == NULL ? m_gethdr(M_NOWAIT, MT_DATA) : m_get(M_NOWAIT, MT_DATA);
		if (m == NULL) {
			uma_zfree(fl->zone, cl);
			bad = 1;
			continue;
		}
		if (top == NULL && ri->iri_nfrags == 1 && len <= MHLEN) {
			memcpy(mtod(m, caddr_t), cl, len);
			uma_zfree(fl->zone, cl);
		} else
			m_cljset(m, cl, fl->bufsize);
		m->m_data += pad;
		m->m_len = len - pad;
		total += m->m_len;
		pad = 0;
		*next = m;
		next = &m->m_next;
	}
	if (bad || top == NULL) {
		m_freem(top);
		return (NULL);
	}
	top->m_pkthdr.len = total;
	return (top);
}

/* Takes what the card received; true if there is more. */
static int
receive(if_ctx_t ctx)
{
	if_txrx_t f = ctx->scctx.isc_txrx;
	int cq = (ctx->sctx->isc_flags & IFLIB_HAS_RXCQ) != 0, left = BUDGET, avail, i, more = 0;
	int *at = cq ? &ctx->cqidx : &ctx->fl[0].cidx;
	struct if_rxd_info ri;
	struct mbuf *m;

	mtx_lock(&ctx->rxlock);
	if ((if_getdrvflags(ctx->ifp) & IFF_DRV_RUNNING) == 0) {
		mtx_unlock(&ctx->rxlock);
		return (0);
	}
	while (left > 0 && (avail = (*f->ift_rxd_available)(ctx->softc, 0, *at, left)) > 0) {
		for (; avail > 0 && left > 0; avail--, left--) {
			memset(&ri, 0, sizeof(ri));
			ri.iri_cidx = *at;
			ri.iri_ifp = ctx->ifp;
			ri.iri_frags = ctx->frags;
			if ((*f->ift_rxd_pkt_get)(ctx->softc, &ri) != 0) {
				if_inc_counter(ctx->ifp, IFCOUNTER_IERRORS, 1);
				left = 0;
				break;
			}
			if (cq)
				ctx->cqidx = ri.iri_cidx % ctx->scctx.isc_nrxd[0];
			if (ri.iri_nfrags == 0)		/* a message, not a packet */
				continue;
			if ((m = assemble(ctx, &ri)) == NULL) {
				if_inc_counter(ctx->ifp, IFCOUNTER_IQDROPS, 1);
				continue;
			}
			m->m_pkthdr.rcvif = ctx->ifp;
			m->m_flags |= ri.iri_flags;
			if (ri.iri_flags & M_VLANTAG)
				m->m_pkthdr.ether_vtag = ri.iri_vtag;
			m->m_pkthdr.csum_flags = ri.iri_csum_flags;
			m->m_pkthdr.csum_data = ri.iri_csum_data;
			if_inc_counter(ctx->ifp, IFCOUNTER_IPACKETS, 1);
			if_inc_counter(ctx->ifp, IFCOUNTER_IBYTES, m->m_pkthdr.len);
			if_input(ctx->ifp, m);
		}
		for (i = 0; i < ctx->sctx->isc_nfl; i++)
			refill(ctx, &ctx->fl[i]);
	}
	/* (also if there was no memory for some the last time) */
	for (i = 0; i < ctx->sctx->isc_nfl; i++)
		refill(ctx, &ctx->fl[i]);
	if (left == 0)
		more = (*f->ift_rxd_available)(ctx->softc, 0, *at, 1) > 0;
	mtx_unlock(&ctx->rxlock);
	return (more);
}

/* ---- sending ---- */

/* Lets go of what the card has sent. */
static void
reclaim(if_ctx_t ctx)
{
	int n;

	while (ctx->txused > 0 && (n = (*ctx->scctx.isc_txrx->ift_txd_credits_update)(ctx->softc, 0, true)) > 0)
		for (; n > 0 && ctx->txused > 0; n--) {
			if (ctx->txm[ctx->txcidx] != NULL) {
				m_freem(ctx->txm[ctx->txcidx]);
				ctx->txm[ctx->txcidx] = NULL;
			}
			ctx->txcidx = (ctx->txcidx + 1) % ctx->txsize;
			ctx->txused--;
		}
}

/* The pieces of it, none larger than a page; -1 if they are too many. */
static int
pieces(struct mbuf *m, bus_dma_segment_t *s, int max)
{
	int n = 0, len, k;
	caddr_t p;

	for (; m != NULL; m = m->m_next)
		for (p = mtod(m, caddr_t), len = m->m_len; len > 0; p += k, len -= k) {
			k = min(len, PAGE_SIZE - ((vm_offset_t)p & PAGE_MASK));
			if (n == max)
				return (-1);
			s[n].ds_addr = fb_vtophys(p);
			s[n++].ds_len = k;
		}
	return (n);
}

static int
encap(if_ctx_t ctx, struct mbuf **mp)
{
	static const uint8_t zeros[64];
	int max = min(ctx->scctx.isc_tx_nsegments > 0 ? ctx->scctx.isc_tx_nsegments : 1, MAXSEGS), n, used, error;
	bus_dma_segment_t segs[MAXSEGS];
	struct if_pkt_info pi;
	struct mbuf *m = *mp, *d;

	n = ctx->scctx.isc_min_frame_size;
	if ((ctx->sctx->isc_flags & IFLIB_NEED_ETHER_PAD) && m->m_pkthdr.len < n && n - m->m_pkthdr.len <= sizeof(zeros))
		(void)m_append(m, n - m->m_pkthdr.len, zeros);
	if ((n = pieces(m, segs, max)) < 0) {
		if ((d = m_defrag(m, M_NOWAIT)) == NULL)
			return (ENOBUFS);
		*mp = m = d;
		if ((n = pieces(m, segs, max)) < 0)
			return (EFBIG);
	}
	memset(&pi, 0, sizeof(pi));
	pi.ipi_segs = segs;
	pi.ipi_nsegs = n;
	pi.ipi_len = m->m_pkthdr.len;
	pi.ipi_pidx = ctx->txpidx;
	pi.ipi_flags = IPI_TX_INTR;
	pi.ipi_mflags = m->m_flags & (M_VLANTAG | M_BCAST | M_MCAST);
	if (m->m_flags & M_VLANTAG)
		pi.ipi_vtag = m->m_pkthdr.ether_vtag;
	if ((error = (*ctx->scctx.isc_txrx->ift_txd_encap)(ctx->softc, &pi)) != 0)
		return (error);
	used = (pi.ipi_new_pidx + ctx->txsize - ctx->txpidx) % ctx->txsize;
	if (used == 0)
		return (EIO);
	ctx->txm[(pi.ipi_new_pidx + ctx->txsize - 1) % ctx->txsize] = m;
	ctx->txpidx = pi.ipi_new_pidx;
	ctx->txused += used;
	return (0);
}

static void
iflib_start(if_t ifp)
{
	if_ctx_t ctx = if_getsoftc(ifp);
	/* (a packet: its pieces, one more for its headers, and what a driver puts before) */
	int most = min(ctx->scctx.isc_tx_nsegments, MAXSEGS) + 3, sent = 0, len;
	struct mbuf *m;

	mtx_lock(&ctx->txlock);
	if ((if_getdrvflags(ifp) & IFF_DRV_RUNNING) == 0) {
		mtx_unlock(&ctx->txlock);
		return;
	}
	reclaim(ctx);
	while (!if_sendq_empty(ifp)) {
		if (ctx->txsize - ctx->txused - 1 < most) {
			reclaim(ctx);
			if (ctx->txsize - ctx->txused - 1 < most) {
				/* (an interrupt may tell when there is room: not all cards have one for that) */
				if_setdrvflagbits(ifp, IFF_DRV_OACTIVE, 0);
				callout_reset(&ctx->timer, 1, ctx->timer.fn, ctx);
				break;
			}
		}
		if ((m = if_dequeue(ifp)) == NULL)
			break;
		len = m->m_pkthdr.len;
		if (encap(ctx, &m) != 0) {
			if_inc_counter(ifp, IFCOUNTER_OERRORS, 1);
			m_freem(m);
			continue;
		}
		sent++;
		if_inc_counter(ifp, IFCOUNTER_OPACKETS, 1);
		if_inc_counter(ifp, IFCOUNTER_OBYTES, len);
	}
	if (sent > 0)
		(*ctx->scctx.isc_txrx->ift_txd_flush)(ctx->softc, 0, ctx->txpidx);
	mtx_unlock(&ctx->txlock);
}

/* After packets have gone: is there room for those that wait? */
static void
sent(if_ctx_t ctx)
{
	int room;

	mtx_lock(&ctx->txlock);
	if ((if_getdrvflags(ctx->ifp) & IFF_DRV_RUNNING) == 0) {
		mtx_unlock(&ctx->txlock);
		return;
	}
	reclaim(ctx);
	room = ctx->txsize - ctx->txused - 1 >= min(ctx->scctx.isc_tx_nsegments, MAXSEGS) + 3;
	if (room && (if_getdrvflags(ctx->ifp) & IFF_DRV_OACTIVE))
		if_setdrvflagbits(ctx->ifp, 0, IFF_DRV_OACTIVE);
	mtx_unlock(&ctx->txlock);
	if (room && !if_sendq_empty(ctx->ifp))
		iflib_start(ctx->ifp);
}

static void
iflib_timer(void *arg)
{
	if_ctx_t ctx = arg;

	sent(ctx);
	if (if_getdrvflags(ctx->ifp) & IFF_DRV_RUNNING) {
		if (ticks - ctx->asked >= hz) {
			ctx->asked = ticks;
			IFDI(ctx, "timer", 0);
			/* (not all cards tell when the cable comes and goes) */
			iflib_admin_intr_deferred(ctx);
		}
		callout_reset(&ctx->timer, if_getdrvflags(ctx->ifp) & IFF_DRV_OACTIVE ? 1 : hz / 2, iflib_timer, ctx);
	}
}

/* ---- up and down ---- */

static void
stop(if_ctx_t ctx)
{
	struct freelist *fl;
	int i;

	if_setdrvflagbits(ctx->ifp, IFF_DRV_OACTIVE, IFF_DRV_RUNNING);
	callout_drain(&ctx->timer);
	IFDI(ctx, "intr_disable");
	DELAY(1000);
	IFDI(ctx, "stop");
	DELAY(1000);
	mtx_lock(&ctx->txlock);
	for (i = 0; i < ctx->txsize; i++)
		if (ctx->txm[i] != NULL) {
			m_freem(ctx->txm[i]);
			ctx->txm[i] = NULL;
		}
	ctx->txpidx = ctx->txcidx = ctx->txused = 0;
	for (i = 0; i < ctx->sctx->isc_ntxqs; i++)
		memset(ctx->tx.di[i].idi_vaddr, 0, ctx->tx.di[i].idi_size);
	mtx_unlock(&ctx->txlock);
	mtx_lock(&ctx->rxlock);
	ctx->cqidx = 0;
	for (fl = ctx->fl; fl < &ctx->fl[ctx->sctx->isc_nfl]; fl++) {
		for (i = 0; i < fl->size; i++)
			if (fl->cl[i] != NULL) {
				uma_zfree(fl->zone, fl->cl[i]);
				fl->cl[i] = NULL;
			}
		fl->pidx = fl->cidx = fl->credits = 0;
	}
	for (i = 0; i < ctx->sctx->isc_nrxqs; i++)
		memset(ctx->rx.di[i].idi_vaddr, 0, ctx->rx.di[i].idi_size);
	mtx_unlock(&ctx->rxlock);
}

static void
start(if_ctx_t ctx)
{
	int i;

	stop(ctx);
	for (i = 0; i < ctx->sctx->isc_nfl; i++) {
		ctx->fl[i].bufsize = ctx->scctx.isc_rxd_buf_size[i] != 0 ? ctx->scctx.isc_rxd_buf_size[i] : iflib_get_rx_mbuf_sz(ctx);
		ctx->fl[i].zone = m_getzone(ctx->fl[i].bufsize);
	}
	IFDI(ctx, "init");
	mtx_lock(&ctx->rxlock);
	for (i = 0; i < ctx->sctx->isc_nfl; i++)
		refill(ctx, &ctx->fl[i]);
	mtx_unlock(&ctx->rxlock);
	if_setdrvflagbits(ctx->ifp, IFF_DRV_RUNNING, IFF_DRV_OACTIVE);
	IFDI(ctx, "intr_enable");
	if (ctx->scctx.isc_intr == IFLIB_INTR_MSIX) {
		(void)IFDI_INT(ctx, "rx_queue_intr_enable", 0);
		(void)IFDI_INT(ctx, "tx_queue_intr_enable", 0);
	}
	callout_reset(&ctx->timer, hz / 2, iflib_timer, ctx);
}

static void
iflib_init(void *arg)
{
	if_ctx_t ctx = arg;

	sx_xlock(&ctx->lock);
	start(ctx);
	sx_xunlock(&ctx->lock);
}

static void
reset_task(void *arg, int n)
{
	if_ctx_t ctx = arg;

	sx_xlock(&ctx->lock);
	if (if_getflags(ctx->ifp) & IFF_UP)
		start(ctx);
	sx_xunlock(&ctx->lock);
}

static void
admin_task(void *arg, int n)
{
	if_ctx_t ctx = arg;

	sx_xlock(&ctx->lock);
	IFDI(ctx, "update_admin_status");
	(void)IFDI_INT(ctx, "link_intr_enable");
	sx_xunlock(&ctx->lock);
}

void iflib_request_reset(if_ctx_t ctx) { taskqueue_enqueue(taskqueue_thread, &ctx->reset); }
void iflib_admin_intr_deferred(if_ctx_t ctx) { taskqueue_enqueue(taskqueue_thread, &ctx->admin); }
void iflib_tx_intr_deferred(if_ctx_t ctx, int q) { sent(ctx); }
void iflib_rx_intr_deferred(if_ctx_t ctx, int q) { while (receive(ctx)) kern_yield(PRI_USER); }
void iflib_led_create(if_ctx_t ctx) { }

void
iflib_link_state_change(if_ctx_t ctx, int state, uint64_t rate)
{
	if_setbaudrate(ctx->ifp, rate);
	if_link_state_change(ctx->ifp, state);
}

static int
iflib_ioctl(if_t ifp, u_long command, caddr_t data)
{
	if_ctx_t ctx = if_getsoftc(ifp);
	struct ifreq *ifr = (struct ifreq *)data;
	int error = 0, run = (if_getdrvflags(ifp) & IFF_DRV_RUNNING) != 0, flags;

	switch (command) {
	case SIOCSIFMTU:
		sx_xlock(&ctx->lock);
		if (ifr->ifr_mtu != if_getmtu(ifp)) {
			if (run)
				stop(ctx);
			if ((error = IFDI_INT(ctx, "mtu_set", (uint32_t)ifr->ifr_mtu)) == 0)
				if_setmtu(ifp, ifr->ifr_mtu);
			if (run)
				start(ctx);
		}
		sx_xunlock(&ctx->lock);
		break;
	case SIOCSIFFLAGS:
		sx_xlock(&ctx->lock);
		flags = if_getflags(ifp);
		if (flags & IFF_UP) {
			if (!run)
				start(ctx);
			if (!run || ((flags ^ ctx->flags) & (IFF_PROMISC | IFF_ALLMULTI)))
				error = IFDI_INT(ctx, "promisc_set", flags);
		} else if (run)
			stop(ctx);
		ctx->flags = flags;
		sx_xunlock(&ctx->lock);
		break;
	case SIOCADDMULTI:
	case SIOCDELMULTI:
		if (run) {
			sx_xlock(&ctx->lock);
			IFDI(ctx, "multi_set");
			sx_xunlock(&ctx->lock);
		}
		break;
	case SIOCSIFMEDIA:
	case SIOCGIFMEDIA:
		error = ifmedia_ioctl(ifp, ifr, ctx->mediap, command);
		break;
	default:
		error = ether_ioctl(ifp, command, data);
		break;
	}
	return (error);
}

static int
media_change(if_t ifp)
{
	if_ctx_t ctx = if_getsoftc(ifp);
	int error;

	sx_xlock(&ctx->lock);
	if ((error = IFDI_INT(ctx, "media_change")) == 0 && (if_getdrvflags(ifp) & IFF_DRV_RUNNING))
		start(ctx);
	sx_xunlock(&ctx->lock);
	return (error);
}

static void
media_status(if_t ifp, struct ifmediareq *ifmr)
{
	if_ctx_t ctx = if_getsoftc(ifp);

	sx_xlock(&ctx->lock);
	IFDI(ctx, "update_admin_status");
	IFDI(ctx, "media_status", ifmr);
	sx_xunlock(&ctx->lock);
}

static uint64_t
get_counter(if_t ifp, ift_counter c)
{
	if_ctx_t ctx = if_getsoftc(ifp);
	uint64_t (*f)(if_ctx_t, ift_counter) = ifdi(ctx, "ifdi_get_counter");

	return (f != NULL ? (*f)(ctx, c) : if_get_counter_default(ifp, c));
}

/* ---- interrupts ---- */

static void
isr_thread(void *arg)
{
	struct isr *q = arg;
	if_ctx_t ctx = q->ctx;
	int r = q->filter != NULL ? (*q->filter)(q->arg) : FILTER_SCHEDULE_THREAD;

	if ((r & FILTER_SCHEDULE_THREAD) == 0)
		return;
	switch (q->type) {
	case IFLIB_INTR_RX:
	case IFLIB_INTR_RXTX:
		sent(ctx);
		while (receive(ctx)) {
			sent(ctx);
			kern_yield(PRI_USER);
		}
		if ((if_getdrvflags(ctx->ifp) & IFF_DRV_RUNNING) == 0)
			break;
		if (q == ctx->legacy)
			IFDI(ctx, "intr_enable");
		else {
			(void)IFDI_INT(ctx, "rx_queue_intr_enable", 0);
			if (q->type == IFLIB_INTR_RXTX)
				(void)IFDI_INT(ctx, "tx_queue_intr_enable", 0);
		}
		break;
	case IFLIB_INTR_TX:
		sent(ctx);
		if (if_getdrvflags(ctx->ifp) & IFF_DRV_RUNNING)
			(void)IFDI_INT(ctx, "tx_queue_intr_enable", 0);
		break;
	case IFLIB_INTR_ADMIN:
		iflib_admin_intr_deferred(ctx);
		break;
	default:
		break;
	}
}

int
iflib_irq_alloc_generic(if_ctx_t ctx, if_irq_t irq, int rid, iflib_intr_type_t type, driver_filter_t *filter, void *arg, int qid, const char *name)
{
	struct isr *q = malloc(sizeof(*q), M_DEVBUF, M_WAITOK | M_ZERO);
	int error;

	q->ctx = ctx;
	q->filter = filter;
	q->arg = arg;
	q->type = type;
	if (rid == 0 || ctx->scctx.isc_intr != IFLIB_INTR_MSIX)
		ctx->legacy = q;
	irq->ii_tag = NULL;
	irq->ii_res = bus_alloc_resource_any(ctx->dev, SYS_RES_IRQ, &rid, RF_SHAREABLE | RF_ACTIVE);
	if (irq->ii_res == NULL) {
		device_printf(ctx->dev, "no interrupt %d for %s\n", rid, name);
		return (ENOMEM);
	}
	error = bus_setup_intr(ctx->dev, irq->ii_res, INTR_MPSAFE | INTR_TYPE_NET, NULL, isr_thread, q, &irq->ii_tag);
	if (error != 0)
		device_printf(ctx->dev, "interrupt %d for %s: error %d\n", rid, name, error);
	return (error);
}

/* (one that no interrupt of the card stands for: what it would do is done with the others) */
void
iflib_softirq_alloc_generic(if_ctx_t ctx, if_irq_t irq, iflib_intr_type_t type, void *arg, int qid, const char *name)
{
}

void
iflib_irq_free(if_ctx_t ctx, if_irq_t irq)
{
	if (irq->ii_tag != NULL)
		bus_teardown_intr(ctx->dev, irq->ii_res, irq->ii_tag);
	if (irq->ii_res != NULL)
		bus_release_resource(ctx->dev, SYS_RES_IRQ, rman_get_rid(irq->ii_res), irq->ii_res);
	irq->ii_res = irq->ii_tag = NULL;
}

/* ---- the card itself ---- */

static if_shared_ctx_t
shared(device_t dev)
{
	void *(*f)(device_t) = fb_method(dev, "device_register");
	if_shared_ctx_t s = f != NULL ? (*f)(dev) : NULL;

	return (s != NULL && s->isc_magic == IFLIB_MAGIC ? s : NULL);
}

int
iflib_device_probe(device_t dev)
{
	if_shared_ctx_t s = shared(dev);
	const pci_vendor_info_t *v;

	if (s == NULL)
		return (ENXIO);
	for (v = s->isc_vendor_info; v->pvi_vendor_id != 0; v++)
		if (pci_get_vendor(dev) == v->pvi_vendor_id && pci_get_device(dev) == v->pvi_device_id &&
		    (v->pvi_subvendor_id == 0 || v->pvi_subvendor_id == pci_get_subvendor(dev)) &&
		    (v->pvi_subdevice_id == 0 || v->pvi_subdevice_id == pci_get_subdevice(dev)) &&
		    (v->pvi_rev_id == 0 || v->pvi_rev_id == pci_get_revid(dev))) {
			device_set_desc(dev, v->pvi_name);
			return (BUS_PROBE_DEFAULT);
		}
	return (ENXIO);
}

/* A vector for the queues and those that the driver wants besides; a single one if the card has no more. */
static int
vectors(if_ctx_t ctx)
{
	if_softc_ctx_t c = &ctx->scctx;
	int want = max(ctx->sctx->isc_admin_intrcnt, 0) + 1, n;

	if (ctx->sctx->isc_flags & IFLIB_SKIP_MSIX)
		return (c->isc_vectors);
	n = want;
	if (c->isc_msix_bar != 0 && !c->isc_disable_msix && pci_msix_count(ctx->dev) >= want && pci_alloc_msix(ctx->dev, &n) == 0) {
		if (n == want) {
			c->isc_intr = IFLIB_INTR_MSIX;
			return (c->isc_vectors = n);
		}
		pci_release_msi(ctx->dev);
	}
	n = 1;
	c->isc_intr = pci_msi_count(ctx->dev) > 0 && pci_alloc_msi(ctx->dev, &n) == 0 ? IFLIB_INTR_MSI : IFLIB_INTR_LEGACY;
	return (c->isc_vectors = 1);
}

/* A driver's rings in memory; NULL in *va where there is none for them. */
static int
rings(if_ctx_t ctx, struct ring *r, int n, const uint32_t *sizes, caddr_t *va, uint64_t *pa)
{
	int i;

	for (i = 0; i < n; i++) {
		if (iflib_dma_alloc(ctx, sizes[i], &r->di[i], 0) != 0)
			return (ENOMEM);
		va[i] = r->di[i].idi_vaddr;
		pa[i] = r->di[i].idi_paddr;
	}
	return (0);
}

static void
let_go(if_ctx_t ctx)
{
	int i;

	for (i = 0; i < QUEUES; i++) {
		iflib_dma_free(&ctx->tx.di[i]);
		iflib_dma_free(&ctx->rx.di[i]);
		free(ctx->fl[i].cl, M_DEVBUF);
	}
	free(ctx->txm, M_DEVBUF);
	pci_release_msi(ctx->dev);
	if_free(ctx->ifp);
	sx_destroy(&ctx->lock);
	mtx_destroy(&ctx->txlock);
	mtx_destroy(&ctx->rxlock);
	device_set_softc(ctx->dev, NULL);
	free(ctx->softc, M_DEVBUF);
	free(ctx, M_DEVBUF);
}

int
iflib_device_attach(device_t dev)
{
	if_shared_ctx_t s = shared(dev);
	caddr_t va[QUEUES];
	uint64_t pa[QUEUES];
	if_softc_ctx_t c;
	if_ctx_t ctx;
	if_t ifp;
	int error, i, n;

	if (s == NULL)
		return (ENXIO);
	ctx = malloc(sizeof(*ctx), M_DEVBUF, M_WAITOK | M_ZERO);
	ctx->softc = malloc(s->isc_driver->size, M_DEVBUF, M_WAITOK | M_ZERO);
	ctx->dev = dev;
	ctx->sctx = s;
	c = &ctx->scctx;
	device_set_softc(dev, ctx);
	sx_init(&ctx->lock, "iflib");
	mtx_init(&ctx->txlock, "iflib tx", NULL, MTX_DEF);
	mtx_init(&ctx->rxlock, "iflib rx", NULL, MTX_DEF);
	callout_init(&ctx->timer, 1);
	ctx->timer.fn = iflib_timer;
	TASK_INIT(&ctx->admin, 0, admin_task, ctx);
	TASK_INIT(&ctx->reset, 0, reset_task, ctx);
	for (i = 0; i < s->isc_ntxqs; i++)
		c->isc_ntxd[i] = s->isc_ntxd_default[i];
	for (i = 0; i < s->isc_nrxqs; i++)
		c->isc_nrxd[i] = s->isc_nrxd_default[i];
	ifp = ctx->ifp = if_alloc_dev(IFT_ETHER, dev);
	if_initname(ifp, device_get_name(dev), device_get_unit(dev));
	if_setsoftc(ifp, ctx);
	if_setflags(ifp, IFF_BROADCAST | IFF_SIMPLEX | IFF_MULTICAST);
	if_setmtu(ifp, ETHERMTU);
	if_setinitfn(ifp, iflib_init);
	if_setioctlfn(ifp, iflib_ioctl);
	if_setstartfn(ifp, iflib_start);
	if_setgetcounterfn(ifp, get_counter);
	ctx->mediap = c->isc_media = &ctx->media;
	ifmedia_init(&ctx->media, IFM_IMASK, media_change, media_status);

	sx_xlock(&ctx->lock);
	if ((error = IFDI_INT(ctx, "attach_pre")) != 0) {
		sx_xunlock(&ctx->lock);
		let_go(ctx);
		return (error > 0 ? error : ENXIO);
	}
	/* (some want another) */
	ctx->mediap = c->isc_media;
	c->isc_ntxqsets = c->isc_nrxqsets = 1;
	if (c->isc_max_frame_size == 0)
		c->isc_max_frame_size = ETHERMTU + ETHER_HDR_LEN + ETHER_CRC_LEN;
	if_setcapabilities(ifp, c->isc_capabilities);
	if_setcapenable(ifp, c->isc_capenable);
	if_setsendqlen(ifp, c->isc_ntxd[0]);

	n = vectors(ctx);
	ctx->txsize = c->isc_ntxd[s->isc_flags & IFLIB_HAS_TXCQ ? 1 : 0];
	ctx->txm = malloc(ctx->txsize * sizeof(*ctx->txm), M_DEVBUF, M_WAITOK | M_ZERO);
	for (i = 0; i < s->isc_nfl; i++) {
		ctx->fl[i].size = c->isc_nrxd[i + (s->isc_flags & IFLIB_HAS_RXCQ ? 1 : 0)];
		ctx->fl[i].cl = malloc(ctx->fl[i].size * sizeof(caddr_t), M_DEVBUF, M_WAITOK | M_ZERO);
	}
	if ((error = rings(ctx, &ctx->tx, s->isc_ntxqs, c->isc_txqsizes, va, pa)) == 0 &&
	    (error = IFDI_INT(ctx, "tx_queues_alloc", va, pa, s->isc_ntxqs, 1)) == 0 &&
	    (error = rings(ctx, &ctx->rx, s->isc_nrxqs, c->isc_rxqsizes, va, pa)) == 0)
		error = IFDI_INT(ctx, "rx_queues_alloc", va, pa, s->isc_nrxqs, 1);
	if (error == 0) {
		IFDI(ctx, "intr_disable");
		if (c->isc_intr == IFLIB_INTR_MSIX)
			error = IFDI_INT(ctx, "msix_intr_assign", n);
		else {
			if (c->isc_intr == IFLIB_INTR_MSI)
				error = IFDI_INT(ctx, "msix_intr_assign", 1);
			if (error == 0)
				error = iflib_irq_alloc_generic(ctx, &ctx->irq, c->isc_intr == IFLIB_INTR_MSI ? 1 : 0,
				    IFLIB_INTR_RXTX, c->isc_txrx->ift_legacy_intr, ctx->softc, 0, "irq0");
		}
	}
	if (error != 0) {
		device_printf(dev, "rings or interrupts: error %d\n", error);
		goto no;
	}
	ether_ifattach(ifp, ctx->mac);
	if ((error = IFDI_INT(ctx, "attach_post")) != 0) {
		device_printf(dev, "attach_post: error %d\n", error);
		ether_ifdetach(ifp);
		goto no;
	}
	sx_xunlock(&ctx->lock);
	if_setgetcounterfn(ifp, get_counter);
	return (0);

no:
	IFDI(ctx, "intr_disable");
	(void)IFDI_INT(ctx, "detach");
	IFDI(ctx, "queues_free");
	iflib_irq_free(ctx, &ctx->irq);
	sx_xunlock(&ctx->lock);
	let_go(ctx);
	return (error > 0 ? error : ENXIO);
}

int
iflib_device_detach(device_t dev)
{
	if_ctx_t ctx = device_get_softc(dev);

	ctx->detaching = 1;
	ether_ifdetach(ctx->ifp);
	sx_xlock(&ctx->lock);
	stop(ctx);
	sx_xunlock(&ctx->lock);
	taskqueue_drain(taskqueue_thread, &ctx->admin);
	taskqueue_drain(taskqueue_thread, &ctx->reset);
	sx_xlock(&ctx->lock);
	(void)IFDI_INT(ctx, "detach");
	IFDI(ctx, "queues_free");
	iflib_irq_free(ctx, &ctx->irq);
	sx_xunlock(&ctx->lock);
	let_go(ctx);
	return (0);
}

int
iflib_device_shutdown(device_t dev)
{
	if_ctx_t ctx = device_get_softc(dev);

	sx_xlock(&ctx->lock);
	stop(ctx);
	IFDI(ctx, "shutdown");
	sx_xunlock(&ctx->lock);
	return (0);
}

int
iflib_device_suspend(device_t dev)
{
	if_ctx_t ctx = device_get_softc(dev);

	sx_xlock(&ctx->lock);
	if (if_getdrvflags(ctx->ifp) & IFF_DRV_RUNNING)
		stop(ctx);
	(void)IFDI_INT(ctx, "suspend");
	sx_xunlock(&ctx->lock);
	return (0);
}

int
iflib_device_resume(device_t dev)
{
	if_ctx_t ctx = device_get_softc(dev);

	sx_xlock(&ctx->lock);
	(void)IFDI_INT(ctx, "resume");
	if (if_getflags(ctx->ifp) & IFF_UP)
		start(ctx);
	sx_xunlock(&ctx->lock);
	return (0);
}
