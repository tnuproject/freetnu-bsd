/*
 * Interfaces of FreeBSD's drivers on OpenBSD's struct ifnet, which
 * freetnu/if_freetnu.c gives to the kernel's network stack.
 *
 * What is to be sent waits in a queue of ours for a thread: the stack above
 * may call from an interrupt, and these drivers take locks that sleep.
 * Checksums and segments are the stack's; the cards are not asked for them.
 */
#define FB_CORE
#include "../include/fb.h"
#include <freetnu.h>
#include <netinet/ip6.h>

#define DRV_RUNNING	0x40
#define DRV_OACTIVE	0x400
/* the capabilities that nothing here makes use of: TSO, LRO, TLS, TOE, netmap, ... */
#define NOT_HERE	(1 << 6 | 1 << 8 | 1 << 9 | 1 << 10 | 1 << 14 | 1 << 15 | 1 << 16 | 1 << 18 | 1 << 20 | 1 << 24 | 1 << 26 | 1 << 27 | 1 << 28 | 1 << 29 | 1 << 30)

static fb_if_t all[16];

/* A capability that is asked for and cannot be: names.h has the same through fb_if_caps(). */
int fb_if_caps(int c) { return (c & ~NOT_HERE); }

/* ---- sending ---- */

static int
may_send(fb_if_t i)
{
	return ((i->drv_flags & (DRV_RUNNING | DRV_OACTIVE)) == DRV_RUNNING);
}

static void
send(void *a, int n)
{
	fb_if_t i = a;
	struct mbuf *m;

	if (i->transmit == NULL) {
		if (i->start != NULL && may_send(i) && !ml_empty(&i->sendq))
			(*i->start)(i);
		return;
	}
	while ((m = fb_if_dequeue(i)) != NULL)
		(*i->transmit)(i, m);
}

struct mbuf *
fb_if_dequeue(fb_if_t i)
{
	struct mbuf *m;
	int s = splnet();

	m = ml_dequeue(&i->sendq);
	splx(s);
	return (m);
}

void
fb_if_prepend(fb_if_t i, struct mbuf *m)
{
	struct mbuf_list l = MBUF_LIST_INITIALIZER();
	int s = splnet();

	ml_enqueue(&l, m);
	ml_enlist(&l, &i->sendq);
	i->sendq = l;
	splx(s);
}

static void
ifn_start(struct ifnet *ifp)
{
	fb_if_t i = (fb_if_t)ifp;
	struct mbuf *m;
	int s;

	while ((m = ifq_dequeue(&ifp->if_snd)) != NULL) {
		s = splnet();
		if (ml_len(&i->sendq) >= i->sendmax) {
			splx(s);
			m_freem(m);
			ifp->if_oerrors++;
			continue;
		}
		ml_enqueue(&i->sendq, m);
		splx(s);
	}
	fb_enqueue(i->txq, &i->txt);
}

/* The driver may have been full: whatever it has done since, it is asked again. */
void
fb_if_kick(fb_if_t i)
{
	if (i->attached && !ml_empty(&i->sendq))
		fb_enqueue(i->txq, &i->txt);
}

/* ---- receiving ---- */

void
fb_if_input(fb_if_t i, struct mbuf *m)
{
	struct mbuf_list l = MBUF_LIST_INITIALIZER();
	struct mbuf *next;
	int s;

	/* (several frames may come at once, joined by m_nextpkt) */
	for (; m != NULL; m = next) {
		next = m->m_nextpkt;
		m->m_nextpkt = NULL;
		m->m_pkthdr.ph_cookie = NULL;
		m->m_pkthdr.ph_rtableid = 0;
		m->m_pkthdr.ph_mss = 0;
		m->m_pkthdr.csum_flags = 0;
		ml_enqueue(&l, m);
	}
	s = splnet();
	if_input(&i->ac.ac_if, &l);
	splx(s);
}

/* ---- what is asked of it ---- */

static int
ifn_ioctl(struct ifnet *ifp, u_long cmd, caddr_t data)
{
	fb_if_t i = (fb_if_t)ifp;
	int e;

	if (i->ioctl == NULL)
		return (ENXIO);
	switch (cmd) {
	case SIOCADDMULTI:
	case SIOCDELMULTI:
		e = ether_ioctl(ifp, &i->ac, cmd, data);
		if (e != ENETRESET)
			return (e);
		return (i->drv_flags & DRV_RUNNING ? (*i->ioctl)(i, cmd, data) : 0);
	case SIOCSIFFLAGS:
		e = (*i->ioctl)(i, cmd, data);
		/* (some only do it when asked again) */
		if (e == 0 && (ifp->if_flags & IFF_UP) && !(i->drv_flags & DRV_RUNNING) && i->init != NULL)
			(*i->init)(i->softc);
		break;
	case SIOCSIFADDR:
		return (0);
	default:
		e = (*i->ioctl)(i, cmd, data);
		break;
	}
	/* a positive number is an errno; a negative one is FreeBSD's own */
	return (e < 0 ? EIO : e);
}

/* ether_ioctl() of FreeBSD's: what is left to it */
int
fb_if_ioctl(fb_if_t i, u_long cmd, caddr_t data)
{
	struct ifreq *r = (struct ifreq *)data;

	switch (cmd) {
	case SIOCSIFMTU:
		if (r->ifr_mtu < ETHERMIN || r->ifr_mtu > i->ac.ac_if.if_hardmtu)
			return (EINVAL);
		i->ac.ac_if.if_mtu = r->ifr_mtu;
		return (0);
	case SIOCSIFADDR:
	case SIOCSIFFLAGS:
		return (0);
	}
	return (ENOTTY);
}

void
fb_if_running(fb_if_t i)
{
	if (i->drv_flags & DRV_RUNNING)
		SET(i->ac.ac_if.if_flags, IFF_RUNNING);
	else
		CLR(i->ac.ac_if.if_flags, IFF_RUNNING);
	if (may_send(i))
		fb_if_kick(i);
}

void
fb_if_link(fb_if_t i, int state)
{
	struct ifnet *ifp = &i->ac.ac_if;

	if (ifp->if_link_state == state)
		return;
	ifp->if_link_state = state;
	if (i->attached)
		if_link_state_change(ifp);
}

/* ---- the interface itself ---- */

fb_if_t
fb_if_alloc(void)
{
	fb_if_t i = malloc(sizeof(*i), M_DEVBUF, M_WAITOK | M_ZERO);

	ml_init(&i->sendq);
	i->sendmax = 1024;
	i->ac.ac_if.if_hardmtu = 9000;
	i->ac.ac_if.if_mtu = ETHERMTU;
	return (i);
}

void
fb_if_name(fb_if_t i, const char *name, int unit)
{
	i->unit = unit;
	snprintf(i->ac.ac_if.if_xname, IFNAMSIZ, "%s%d", name, unit);
}

static void nothing(void *a) { }

/* which device of ours has this softc: `d', or something below it */
static fb_device_t
owner(fb_device_t d, void *softc)
{
	fb_device_t r = NULL;

	for (; d != NULL && r == NULL; d = d->next)
		r = d->softc == softc ? d : owner(d->children, softc);
	return (r);
}

void
fb_if_attach(fb_if_t i, const uint8_t *mac)
{
	struct ifnet *ifp = &i->ac.ac_if;
	int k;

	memcpy(i->ac.ac_enaddr, mac, ETHER_ADDR_LEN);
	/* (freetnu_if_location() finds the card by it) */
	ifp->if_softc = i->dev != NULL ? i->dev : (void *)i;
	while (i->dev != NULL && i->dev->parent != NULL) {
		i->dev = i->dev->parent;
		ifp->if_softc = i->dev;
	}
	ifp->if_flags |= IFF_BROADCAST | IFF_SIMPLEX | IFF_MULTICAST;
	ifp->if_ioctl = ifn_ioctl;
	ifp->if_start = ifn_start;
	ifp->if_capabilities = IFCAP_VLAN_MTU;
	ifq_init_maxlen(&ifp->if_snd, MAX(i->sendmax, 512));
	i->txt.fn = send;
	i->txt.ctx = i;
	i->txq = fb_taskq_create(ifp->if_xname);
	fb_taskq_threads(&i->txq, 1, "%s-send", ifp->if_xname);
	for (k = 0; k < nitems(all) && all[k] != NULL; k++)
		;
	if (k < nitems(all))
		all[k] = i;
	i->attached = 1;
	if_attach(ifp);
	ether_ifattach(ifp);
	fb_if_running(i);
}

void
fb_if_detach(fb_if_t i)
{
	int k;

	if (!i->attached)
		return;
	i->attached = 0;
	for (k = 0; k < nitems(all); k++)
		if (all[k] == i)
			all[k] = NULL;
	ether_ifdetach(&i->ac.ac_if);
	if_detach(&i->ac.ac_if);
	fb_drain(i->txq, &i->txt);
	fb_taskq_free(i->txq);
	i->txq = NULL;
	ml_purge(&i->sendq);
}

void
fb_if_free(fb_if_t i)
{
	/* (if_freetnu.c keeps a record that points to it: see freetnu_ether_ifdetach()) */
	i->softc = NULL;
	i->ioctl = NULL;
	i->start = NULL;
	i->transmit = NULL;
}

/* Before sleep the interfaces of a card go down, and those that were up come back. */
void
fb_if_power(fb_device_t d, int on)
{
	static u_char was[nitems(all)];
	struct ifnet *ifp;
	int k;

	for (k = 0; k < nitems(all); k++) {
		if (all[k] == NULL || (d != NULL && all[k]->dev != d))
			continue;
		ifp = &all[k]->ac.ac_if;
		if (!on) {
			was[k] = (ifp->if_flags & IFF_UP) != 0;
			CLR(ifp->if_flags, IFF_UP);
		} else if (was[k]) {
			SET(ifp->if_flags, IFF_UP);
		} else {
			continue;
		}
		ifn_ioctl(ifp, SIOCSIFFLAGS, NULL);
	}
}

/* ---- addresses ---- */

static int
each_multi(fb_if_t i, u_int (*f)(void *, struct sockaddr_dl *, u_int), void *arg)
{
	struct ether_multistep step;
	struct ether_multi *e;
	struct sockaddr_dl dl;
	u_int n = 0;

	ETHER_FIRST_MULTI(step, &i->ac, e);
	while (e != NULL) {
		/* (a range is all of them: IFF_ALLMULTI says that) */
		if (memcmp(e->enm_addrlo, e->enm_addrhi, ETHER_ADDR_LEN) == 0) {
			memset(&dl, 0, sizeof(dl));
			dl.sdl_len = sizeof(dl);
			dl.sdl_family = AF_LINK;
			dl.sdl_type = IFT_ETHER;
			dl.sdl_alen = ETHER_ADDR_LEN;
			memcpy(dl.sdl_data, e->enm_addrlo, ETHER_ADDR_LEN);
			n += f != NULL ? (*f)(arg, &dl, n) : 1;
		}
		ETHER_NEXT_MULTI(step, e);
	}
	return (n);
}

u_int fb_if_foreach_multi(fb_if_t i, u_int (*f)(void *, struct sockaddr_dl *, u_int), void *arg) { return (each_multi(i, f, arg)); }
int fb_if_nmulti(fb_if_t i) { return (each_multi(i, NULL, NULL)); }

u_int
fb_if_foreach_uni(fb_if_t i, u_int (*f)(void *, struct sockaddr_dl *, u_int), void *arg)
{
	struct sockaddr_dl dl;

	memset(&dl, 0, sizeof(dl));
	dl.sdl_len = sizeof(dl);
	dl.sdl_family = AF_LINK;
	dl.sdl_type = IFT_ETHER;
	dl.sdl_alen = ETHER_ADDR_LEN;
	memcpy(dl.sdl_data, i->ac.ac_enaddr, ETHER_ADDR_LEN);
	return ((*f)(arg, &dl, 0));
}

/* IFCOUNTER_*, in FreeBSD's order */
void
fb_if_count(fb_if_t i, int what, int64_t n)
{
	struct ifnet *ifp = &i->ac.ac_if;

	if (what >= 0 && what < nitems(i->cnt))
		i->cnt[what] += n;
	switch (what) {
	/* (received frames and bytes, and those sent, the stack counts) */
	case 1: ifp->if_ierrors += n; break;
	case 3: ifp->if_oerrors += n; break;
	case 4: ifp->if_collisions += n; break;
	case 9: ifp->if_iqdrops += n; break;
	case 10: ifp->if_oqdrops += n; break;
	}
}

/* ---- mbufs ---- */

struct mbuf *
fb_getjcl(int how, int flags, int size, int pkt)
{
	struct mbuf *m;

	if (pkt)
		MGETHDR(m, how, MT_DATA);
	else
		MGET(m, how, MT_DATA);
	if (m == NULL)
		return (NULL);
	m->m_len = 0;		/* (OpenBSD's has whatever was there; FreeBSD's drivers add to it) */
	if (size > 0) {
		MCLGETL(m, how, size);
		if (!(m->m_flags & M_EXT)) {
			m_freem(m);
			return (NULL);
		}
	}
	return (m);
}

/* (FreeBSD's gives back another mbuf, or NULL and leaves the old one) */
struct mbuf *fb_defrag(struct mbuf *m, int how) { return (m_defrag(m, how) == 0 ? m : NULL); }
struct mbuf *fb_collapse(struct mbuf *m, int how, int most) { return (m_defrag(m, how) == 0 ? m : NULL); }

int
fb_append(struct mbuf *m, int n, const void *p)
{
	return (m_copyback(m, m->m_pkthdr.len, n, p, M_NOWAIT) == 0);
}

/* ---- packets in memory of the driver's own ---- */

struct ext {
	void	(*fn)(struct mbuf *);
	void	*a1, *a2;
};

static void
ext_free(caddr_t buf, u_int n, void *a)
{
	struct ext *e = a;
	struct mbuf m;

	/* the driver looks at nothing but its own two words */
	memset(&m, 0, sizeof(m));
	m.m_ext.ext_arg = e->a1;
	m.m_ext.ext_buf = e->a2;
	(*e->fn)(&m);
	free(e, M_DEVBUF, sizeof(*e));
}

void
fb_mextadd(struct mbuf *m, void *buf, u_int n, void (*fn)(struct mbuf *), void *a1, void *a2)
{
	static u_int kind;
	struct ext *e = malloc(sizeof(*e), M_DEVBUF, M_NOWAIT);

	if (kind == 0)
		kind = mextfree_register(ext_free);
	if (e == NULL)
		panic("fb_mextadd: no memory");
	e->fn = fn;
	e->a1 = a1;
	e->a2 = a2;
	MEXTADD(m, buf, n, 0, kind, e);
}

/* The same for memory that a driver counts the users of: what is freed calls fn, with the word it gave. */
static void	(*ref_fn)(struct mbuf *);

static void
ref_free(caddr_t buf, u_int n, void *a)
{
	struct mbuf m;

	m.m_ext.ext_arg = a;
	(*ref_fn)(&m);
}

void
fb_mextref(struct mbuf *m, void *buf, u_int n, void (*fn)(struct mbuf *), void *a)
{
	static u_int kind;

	if (kind == 0) {
		ref_fn = fn;
		kind = mextfree_register(ref_free);
	}
	KASSERT(fn == ref_fn);
	MEXTADD(m, buf, n, 0, kind, a);
}

static void
zone_free(caddr_t buf, u_int n, void *z)
{
	fb_zone_put(z, buf);
}

void
fb_zone_mbuf(struct mbuf *m, void *p, struct fb_zone *z)
{
	static u_int kind;

	if (kind == 0)
		kind = mextfree_register(zone_free);
	MEXTADD(m, p, z->size, M_EXTWR, kind, z);
}

/* Where what comes after the headers of an IPv6 packet at `off' begins, and what it is. */
int
fb_ip6_lasthdr(struct mbuf *m, int off, int *proto)
{
	struct ip6_hdr h;
	struct ip6_ext e;
	struct ip6_frag f;
	int n = IPPROTO_IPV6;

	while (off >= 0) {
		*proto = n;
		switch (n) {
		case IPPROTO_IPV6:
			if (m->m_pkthdr.len < off + (int)sizeof(h))
				return (off);
			m_copydata(m, off, sizeof(h), &h);
			n = h.ip6_nxt;
			off += sizeof(h);
			break;
		case IPPROTO_FRAGMENT:
			if (m->m_pkthdr.len < off + (int)sizeof(f))
				return (off);
			m_copydata(m, off, sizeof(f), &f);
			if ((f.ip6f_offlg & IP6F_OFF_MASK) != 0)
				return (off);
			n = f.ip6f_nxt;
			off += sizeof(f);
			break;
		case IPPROTO_AH:
		case IPPROTO_HOPOPTS:
		case IPPROTO_ROUTING:
		case IPPROTO_DSTOPTS:
			if (m->m_pkthdr.len < off + (int)sizeof(e))
				return (off);
			m_copydata(m, off, sizeof(e), &e);
			off += n == IPPROTO_AH ? (e.ip6e_len + 2) << 2 : (e.ip6e_len + 1) << 3;
			n = e.ip6e_nxt;
			break;
		default:
			return (off);
		}
	}
	return (off);
}
