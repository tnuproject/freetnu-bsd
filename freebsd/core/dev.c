/*
 * Devices: OpenBSD's autoconf offers a card, and the drivers of FreeBSD in
 * this image are asked for it as FreeBSD's bus would ask them. What such a
 * driver adds below itself (the ports of a card) is here and nowhere else.
 */
#define FB_CORE
#include "../include/fb.h"
#include <dev/pci/ppbreg.h>
#include <freetnu.h>

void *
fb_method(fb_device_t d, const char *name)
{
	const struct fb_driver *v;
	const struct fb_method *m;

	if (d == NULL || d->mod == NULL)
		return (NULL);
	for (v = d->mod->driver; v != NULL; v = v->base)
		for (m = v->methods; m->name != NULL; m++)
			if (strcmp(m->name, name) == 0)
				return (m->fn);
	return (NULL);
}

static int
call(fb_device_t d, const char *name)
{
	int (*f)(fb_device_t) = fb_method(d, name);

	return (f != NULL ? (*f)(d) : ENXIO);
}

int
fb_printf(fb_device_t d, const char *fmt, ...)
{
	char b[256];
	va_list ap;

	va_start(ap, fmt);
	vsnprintf(b, sizeof(b), fmt, ap);
	va_end(ap);
	return (printf("%s: %s", d->name, b));
}

void
fb_set_desc(fb_device_t d, const char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
	vsnprintf(d->desc, sizeof(d->desc), fmt, ap);
	va_end(ap);
}

/* ---- below a driver ---- */

static int
next_unit(const char *name)
{
	static struct { char name[16]; int n; } u[16];
	int i;

	for (i = 0; i < nitems(u); i++) {
		if (u[i].name[0] == '\0')
			strlcpy(u[i].name, name, sizeof(u[i].name));
		if (strcmp(u[i].name, name) == 0)
			return (u[i].n++);
	}
	return (0);
}

static fb_device_t cards[16];

void *
fb_softc_of(const char *name, int unit)
{
	int i;

	for (i = 0; i < nitems(cards); i++)
		if (cards[i] != NULL && cards[i]->attached && cards[i]->unit == unit && strcmp(cards[i]->mod->driver->name, name) == 0)
			return (cards[i]->softc);
	return (NULL);
}

/* The firmware that is in the driver itself. */
static struct { const char *name; const void *data; size_t size; } inside[8];

void
fb_firmware_add(const char *name, const void *data, size_t size)
{
	int i;

	for (i = 0; i < nitems(inside); i++)
		if (inside[i].name == NULL) {
			inside[i].name = name;
			inside[i].data = data;
			inside[i].size = size;
			return;
		}
	panic("fb_firmware_add: %s", name);
}

const void *
fb_firmware_here(const char *name, size_t *size)
{
	int i;

	for (i = 0; i < nitems(inside) && inside[i].name != NULL; i++)
		if (strcmp(inside[i].name, name) == 0) {
			if (size != NULL)
				*size = inside[i].size;
			return (inside[i].data);
		}
	return (NULL);
}

fb_device_t
fb_add_child(fb_device_t up, const char *name, int unit)
{
	fb_device_t d = malloc(sizeof(*d), M_DEVBUF, M_WAITOK | M_ZERO), *p;

	d->parent = up;
	d->pa = up->pa;
	d->res = up->res;
	d->root = up->root;
	d->unit = unit;
	if (name != NULL)
		strlcpy(d->name, name, sizeof(d->name));
	for (p = &up->children; *p != NULL; p = &(*p)->next)
		;
	*p = d;
	return (d);
}

int
fb_attach_children(fb_device_t up)
{
	const struct fb_module *const *m;
	fb_device_t d;
	int e;

	for (d = up->children; d != NULL; d = d->next) {
		if (d->attached)
			continue;
		for (m = fb_modules; *m != NULL; m++) {
			if (strcmp((*m)->bus, up->mod->driver->name) != 0 || (d->name[0] != '\0' && strcmp(d->name, (*m)->driver->name) != 0))
				continue;
			d->mod = *m;
			/* (or it has one that the driver above gave it) */
			if (d->softc == NULL) {
				d->softc = malloc(MAX((*m)->driver->size, 1), M_DEVBUF, M_WAITOK | M_ZERO);
				d->freesoftc = 1;
			}
			if (call(d, "device_probe") <= 0)
				break;
			if (d->freesoftc) {
				free(d->softc, M_DEVBUF, 0);
				d->softc = NULL;
				d->freesoftc = 0;
			}
			d->mod = NULL;
		}
		if (*m == NULL)
			continue;
		if (d->unit < 0)
			d->unit = next_unit((*m)->driver->name);
		snprintf(d->name, sizeof(d->name), "%s%d", (*m)->driver->name, d->unit);
		if ((e = call(d, "device_attach")) != 0) {
			printf("%s: cannot be started: error %d\n", d->name, e);
			continue;
		}
		d->attached = 1;
	}
	return (0);
}

int
fb_detach_children(fb_device_t up)
{
	fb_device_t d;
	int e;

	for (d = up->children; d != NULL; d = d->next)
		if (d->attached) {
			if ((e = call(d, "device_detach")) != 0)
				return (e);
			d->attached = 0;
		}
	return (0);
}

int
fb_delete_child(fb_device_t up, fb_device_t d)
{
	fb_device_t *p;

	if (d == NULL)
		return (0);
	if (d->attached)
		call(d, "device_detach");
	while (d->children != NULL)
		fb_delete_child(d, d->children);
	for (p = &up->children; *p != NULL; p = &(*p)->next)
		if (*p == d) {
			*p = d->next;
			break;
		}
	if (d->freesoftc)
		free(d->softc, M_DEVBUF, 0);
	free(d, M_DEVBUF, sizeof(*d));
	return (0);
}

int
fb_get_children(fb_device_t up, fb_device_t **list, int *n)
{
	fb_device_t d;

	*n = 0;
	for (d = up->children; d != NULL; d = d->next)
		++*n;
	*list = malloc(MAX(*n, 1) * sizeof(d), M_DEVBUF, M_WAITOK);
	*n = 0;
	for (d = up->children; d != NULL; d = d->next)
		(*list)[(*n)++] = d;
	return (0);
}

/* ---- the card ---- */

static fb_device_t
card(fb_device_t d)
{
	while (d->parent != NULL)
		d = d->parent;
	return (d);
}
#define PC(d)	((d)->pa.pa_pc)
#define TAG(d)	((d)->pa.pa_tag)

uint32_t
fb_pci_read(fb_device_t d, int r, int width)
{
	uint32_t v = pci_conf_read(PC(d), TAG(d), r & ~3) >> (r & 3) * 8;

	return (width == 4 ? v : width == 2 ? v & 0xffff : v & 0xff);
}

void
fb_pci_write(fb_device_t d, int r, uint32_t v, int width)
{
	uint32_t old, mask = width == 2 ? 0xffff : 0xff;
	int s = (r & 3) * 8, cap = 0;

	if (width == 4) {
		pci_conf_write(PC(d), TAG(d), r, v);
		return;
	}
	old = pci_conf_read(PC(d), TAG(d), r & ~3);
	/* the other half of these is a status, whose bits go when written as ones */
	pci_get_capability(PC(d), TAG(d), PCI_CAP_PCIEXPRESS, &cap, NULL);
	if ((r & ~3) == PCI_COMMAND_STATUS_REG || (cap != 0 && (r & ~3) >= cap && (r & ~3) < cap + 0x3c))
		old &= 0x0000ffff;
	pci_conf_write(PC(d), TAG(d), r & ~3, (old & ~(mask << s)) | (v & mask) << s);
}

int fb_pci_cap(fb_device_t d, int c, int *at) { int o = 0, r = pci_get_capability(PC(d), TAG(d), c, &o, NULL); if (r && at != NULL) *at = o; return (r ? 0 : ENOENT); }
int fb_pci_extcap(fb_device_t d, int c, int *at) { int o = 0, r = pci_get_ext_capability(PC(d), TAG(d), c, &o, NULL); if (r && at != NULL) *at = o; return (r ? 0 : ENOENT); }

int
fb_pci_where(fb_device_t d, int what)
{
	int b, s, f;

	pci_decompose_tag(PC(d), TAG(d), &b, &s, &f);
	return (what == 0 ? b : what == 1 ? s : f);
}

/*
 * Clears bits of a register of the PCI Express capability of the port of the
 * processor that the card hangs on, below whatever bridges. Returns what is
 * there then, -1 if there is no such port to be found.
 */
int
fb_pci_root_clear(fb_device_t d, int reg, int bits)
{
	pci_chipset_tag_t pc = PC(d);
	int bus = fb_pci_where(d, 0), steps, b, s, f, cap;
	pcitag_t t;
	pcireg_t v;

	for (steps = 0; steps < 8; steps++) {
		for (b = bus; b >= 0; b--)
			for (s = 0; s < 32; s++)
				for (f = 0; f < 8; f++) {
					t = pci_make_tag(pc, b, s, f);
					v = pci_conf_read(pc, t, PCI_ID_REG);
					if (PCI_VENDOR(v) == 0xffff || PCI_VENDOR(v) == 0) {
						if (f == 0)
							break;
						continue;
					}
					v = pci_conf_read(pc, t, PCI_BHLC_REG);
					if (PCI_HDRTYPE_TYPE(v) == 1 && (pci_conf_read(pc, t, PPB_REG_BUSINFO) >> 8 & 0xff) == bus)
						goto found;
					if (f == 0 && !PCI_HDRTYPE_MULTIFN(v))
						break;
				}
		return (-1);
found:
		if (pci_get_capability(pc, t, PCI_CAP_PCIEXPRESS, &cap, &v) && (v >> 20 & 0xf) == 4) {
			v = pci_conf_read(pc, t, cap + (reg & ~3));
			/* (the other half of these is a status, whose bits go when written as ones) */
			v = (v & ~(bits << (reg & 3) * 8)) & ((reg & 2) ? 0xffff0000 : 0x0000ffff);
			pci_conf_write(pc, t, cap + (reg & ~3), v);
			return (pci_conf_read(pc, t, cap + (reg & ~3)) >> (reg & 3) * 8 & 0xffff);
		}
		if (b == bus)
			return (-1);
		bus = b;
	}
	return (-1);
}

/* Its registers from 0x04 to 0x3c, and what of PCI Express is ours to set. */
void
fb_pci_save(fb_device_t d, int back)
{
	int i, cap = 0;

	d = card(d);
	pci_get_capability(PC(d), TAG(d), PCI_CAP_PCIEXPRESS, &cap, NULL);
	if (!back) {
		for (i = 1; i < 16; i++)
			d->state[i] = pci_conf_read(PC(d), TAG(d), i * 4);
		if (cap != 0) {
			d->state[16] = pci_conf_read(PC(d), TAG(d), cap + 0x08);
			d->state[17] = pci_conf_read(PC(d), TAG(d), cap + 0x10);
			d->state[18] = pci_conf_read(PC(d), TAG(d), cap + 0x28);
		}
		d->saved = 1;
		return;
	}
	if (!d->saved)
		return;
	if (cap != 0) {
		pci_conf_write(PC(d), TAG(d), cap + 0x08, d->state[16] & 0xffff);
		pci_conf_write(PC(d), TAG(d), cap + 0x10, d->state[17] & 0xffff);
		pci_conf_write(PC(d), TAG(d), cap + 0x28, d->state[18] & 0xffff);
	}
	for (i = 15; i >= 3; i--)
		pci_conf_write(PC(d), TAG(d), i * 4, d->state[i]);
	pci_conf_write(PC(d), TAG(d), PCI_COMMAND_STATUS_REG, d->state[1] & 0xffff);
}

/* A reset of this function of the card and of no other. */
int
fb_pci_flr(fb_device_t d)
{
	int cap, i, msi = 0, msix = 0;
	uint32_t m[4], x = 0;

	d = card(d);
	if (!pci_get_capability(PC(d), TAG(d), PCI_CAP_PCIEXPRESS, &cap, NULL) || !(pci_conf_read(PC(d), TAG(d), cap + 4) & 1 << 28))
		return (ENXIO);
	fb_pci_save(d, 0);
	if (pci_get_capability(PC(d), TAG(d), PCI_CAP_MSI, &msi, NULL))
		for (i = 0; i < 4; i++)
			m[i] = pci_conf_read(PC(d), TAG(d), msi + i * 4);
	if (pci_get_capability(PC(d), TAG(d), PCI_CAP_MSIX, &msix, NULL))
		x = pci_conf_read(PC(d), TAG(d), msix);
	pci_conf_write(PC(d), TAG(d), PCI_COMMAND_STATUS_REG, PCI_COMMAND_INTERRUPT_DISABLE);
	for (i = 0; i < 100 && (pci_conf_read(PC(d), TAG(d), cap + 8) & 1 << 21); i++)
		fb_delay(1000);
	pci_conf_write(PC(d), TAG(d), cap + 8, (d->state[16] & 0xffff) | 0x8000);
	for (i = 0; i < 20; i++) {
		fb_delay(100000);
		if ((pci_conf_read(PC(d), TAG(d), PCI_ID_REG) & 0xffff) + 1 > 2)
			break;
	}
	fb_pci_save(d, 1);
	if (msi != 0)
		for (i = 3; i >= 0; i--)
			pci_conf_write(PC(d), TAG(d), msi + i * 4, m[i]);
	if (msix != 0)
		pci_conf_write(PC(d), TAG(d), msix, x);
	return (i == 20 ? EIO : 0);
}

int
fb_pci_vectors(fb_device_t d, int msix)
{
	pci_intr_handle_t ih;
	pcireg_t r;

	d = card(d);
	if (!msix)
		return (pci_intr_map_msi(&d->pa, &ih) == 0);
	if (pci_intr_map_msix(&d->pa, 0, &ih) != 0 || !pci_get_capability(PC(d), TAG(d), PCI_CAP_MSIX, NULL, &r))
		return (0);
	return (MIN((r >> 16 & 0x7ff) + 1, FB_VECTORS - 1));
}

int
fb_pci_alloc(fb_device_t d, int msix, int *n)
{
	int have = fb_pci_vectors(d, msix);

	d = card(d);
	if (have == 0 || d->msi != 0 || *n < 1)
		return (ENXIO);
	*n = MIN(*n, have);
	d->msi = msix ? 2 : 1;
	d->vectors = *n;
	return (0);
}

int fb_pci_release(fb_device_t d) { d = card(d); d->msi = d->vectors = 0; return (0); }

/* which of its memory has the table of MSI-X's, or what is pending: as the number of the register */
int
fb_pci_msix_bar(fb_device_t d, int pba)
{
	int at;

	return (pci_get_capability(PC(d), TAG(d), PCI_CAP_MSIX, &at, NULL) ? 0x10 + 4 * (pci_conf_read(PC(d), TAG(d), at + (pba ? 8 : 4)) & 7) : -1);
}

/* ---- its memory and interrupts ---- */

#define RES_IRQ		1
#define RES_MEMORY	3
#define RES_IOPORT	4

struct fb_res *
fb_alloc_res(fb_device_t d, int type, int *rid, u_long start, u_long end, u_long count, u_int flags)
{
	struct fb_res *r = NULL;
	pcireg_t t;
	int i;

	d = card(d);
	for (i = 0; i < FB_RESOURCES; i++) {
		if (d->res[i].used && d->res[i].type == type && d->res[i].rid == *rid && type != RES_IRQ)
			return (NULL);
		if (!d->res[i].used && r == NULL)
			r = &d->res[i];
	}
	if (r == NULL)
		return (NULL);
	memset(r, 0, sizeof(*r));
	r->dev = d;
	r->type = type;
	r->rid = *rid;
	if (type == RES_IRQ) {
		if (*rid > 0 ? *rid > d->vectors : d->pa.pa_intrpin == PCI_INTERRUPT_PIN_NONE)
			return (NULL);
		r->start = *rid;
		r->size = 1;
	} else {
		if (*rid < PCI_MAPREG_START || *rid >= PCI_MAPREG_END || !pci_mapreg_probe(PC(d), TAG(d), *rid, &t))
			return (NULL);
		if ((PCI_MAPREG_TYPE(t) == PCI_MAPREG_TYPE_IO) != (type == RES_IOPORT))
			return (NULL);
		if (pci_mapreg_map(&d->pa, *rid, t, BUS_SPACE_MAP_LINEAR, &r->t, &r->h, &r->start, &r->size, 0) != 0)
			return (NULL);
		if (type == RES_MEMORY)
			r->at = (uint64_t)bus_space_vaddr(r->t, r->h);
	}
	r->used = 1;
	return (r);
}

/* of a part of the card, whether somebody has it already or not */
static int
where(fb_device_t d, int type, int rid, bus_addr_t *at, bus_size_t *n)
{
	pcireg_t t;

	d = card(d);
	return (type != RES_IRQ && rid >= PCI_MAPREG_START && rid < PCI_MAPREG_END && pci_mapreg_probe(PC(d), TAG(d), rid, &t) &&
	    pci_mapreg_info(PC(d), TAG(d), rid, t, at, n, NULL) == 0);
}

u_long
fb_res_size(fb_device_t d, int type, int rid)
{
	bus_addr_t at;
	bus_size_t n;

	return (where(d, type, rid, &at, &n) ? n : 0);
}

u_long
fb_res_start(fb_device_t d, int type, int rid)
{
	bus_addr_t at;
	bus_size_t n;

	return (where(d, type, rid, &at, &n) ? at : 0);
}

int
fb_release_res(fb_device_t d, int type, int rid, struct fb_res *r)
{
	if (r == NULL || !r->used)
		return (EINVAL);
	if (type != RES_IRQ)
		bus_space_unmap(r->t, r->h, r->size);
	r->used = 0;
	return (0);
}

/* Several at once, those of the list until one of type -1: all or none. */
void
fb_release_resources(fb_device_t d, const struct resource_spec *s, struct fb_res **r)
{
	for (; s->type != -1; s++, r++)
		if (*r != NULL) {
			fb_release_res(d, s->type, s->rid, *r);
			*r = NULL;
		}
}

int
fb_alloc_resources(fb_device_t d, const struct resource_spec *s, struct fb_res **r)
{
	int i, rid;

	for (i = 0; s[i].type != -1; i++)
		r[i] = NULL;
	for (i = 0; s[i].type != -1; i++) {
		rid = s[i].rid;
		if ((r[i] = fb_alloc_res(d, s[i].type, &rid, 0, ~0UL, 1, s[i].flags)) == NULL) {
			fb_release_resources(d, s, r);
			return (ENXIO);
		}
	}
	return (0);
}

struct irq {
	fb_device_t	 d;
	void		*ih;
	int		(*filter)(void *);
	void		(*fn)(void *);
	void		*arg;
	struct fb_taskq	*q;
	struct fb_task	 t;
	int		 line;			/* INTx: it is on until it is masked */
};

static void
line(struct irq *q, int on)
{
	uint32_t c = pci_conf_read(PC(q->d), TAG(q->d), PCI_COMMAND_STATUS_REG) & 0xffff;

	pci_conf_write(PC(q->d), TAG(q->d), PCI_COMMAND_STATUS_REG, on ? c & ~PCI_COMMAND_INTERRUPT_DISABLE : c | PCI_COMMAND_INTERRUPT_DISABLE);
}

static void
irq_thread(void *a, int n)
{
	struct irq *q = a;

	(*q->fn)(q->arg);
	if (q->line)
		line(q, 1);
}

static int
irq_came(void *a)
{
	struct irq *q = a;
	int r;

	/*
	 * Asked although nothing came: what these drivers do in a thread
	 * would be done a thousand times a second. A lost message is found
	 * by the watchdogs that they have.
	 */
	if (!q->line && q->filter == NULL && freetnu_irq_asked())
		return (0);
	if (q->line && !(pci_conf_read(PC(q->d), TAG(q->d), PCI_COMMAND_STATUS_REG) & 1 << 19))
		return (0);
	if (q->filter != NULL) {
		r = (*q->filter)(q->arg);
		if (!(r & 4))			/* FILTER_SCHEDULE_THREAD */
			return ((r & 2) != 0);	/* FILTER_HANDLED */
	}
	if (q->fn == NULL)
		return (1);
	if (q->line)
		line(q, 0);
	fb_enqueue(q->q, &q->t);
	return (1);
}

int
fb_setup_intr(fb_device_t d, struct fb_res *r, int flags, int (*filter)(void *), void (*fn)(void *), void *arg, void **cookie)
{
	struct irq *q;
	pci_intr_handle_t ih;
	int bad;

	*cookie = NULL;
	if (r == NULL || r->type != RES_IRQ)
		return (EINVAL);
	q = malloc(sizeof(*q), M_DEVBUF, M_WAITOK | M_ZERO);
	q->d = card(d);
	q->filter = filter;
	q->fn = fn;
	q->arg = arg;
	q->line = r->rid == 0;
	q->t.fn = irq_thread;
	q->t.ctx = q;
	if (fn != NULL) {
		q->q = fb_taskq_create(d->name);
		if (fb_taskq_threads(&q->q, 1, "%s-irq%d", d->name, r->rid) != 0)
			goto no;
	}
	bad = r->rid == 0 ? pci_intr_map(&q->d->pa, &ih) : q->d->msi == 2 ? pci_intr_map_msix(&q->d->pa, r->rid - 1, &ih) : pci_intr_map_msi(&q->d->pa, &ih);
	if (bad || (q->ih = pci_intr_establish(PC(d), ih, IPL_NET, irq_came, q, d->name)) == NULL)
		goto no;
	if (r->rid <= 1)
		printf("%s: %s\n", d->name, pci_intr_string(PC(d), ih));
	*cookie = q;
	return (0);
no:
	printf("%s: no interrupt\n", d->name);
	fb_taskq_free(q->q);
	free(q, M_DEVBUF, sizeof(*q));
	return (ENXIO);
}

int
fb_teardown_intr(fb_device_t d, struct fb_res *r, void *cookie)
{
	struct irq *q = cookie;

	if (q == NULL)
		return (EINVAL);
	pci_intr_disestablish(PC(d), q->ih);
	fb_taskq_free(q->q);
	free(q, M_DEVBUF, sizeof(*q));
	return (0);
}

/* ---- OpenBSD's side ---- */

static const struct fb_module *
driver_for(fb_device_t d, struct pci_attach_args *pa)
{
	const struct fb_module *const *m, *best = NULL;
	int r, most = 1;

	d->pa = *pa;
	for (m = fb_modules; *m != NULL; m++) {
		if (strcmp((*m)->bus, "pci") != 0)
			continue;
		d->mod = *m;
		d->softc = malloc(MAX((*m)->driver->size, 1), M_DEVBUF, M_NOWAIT | M_ZERO);
		if (d->softc == NULL)
			break;
		strlcpy(d->name, (*m)->driver->name, sizeof(d->name));
		r = call(d, "device_probe");
		free(d->softc, M_DEVBUF, 0);
		d->softc = NULL;
		/* (0 is best, and below it the nearest to it) */
		if (r <= 0 && (best == NULL || r > most)) {
			best = *m;
			most = r;
		}
	}
	d->mod = best;
	return (best);
}

static int
fbd_match(struct device *parent, void *match, void *aux)
{
	fb_device_t d = malloc(sizeof(*d), M_DEVBUF, M_NOWAIT | M_ZERO);
	int r = 0;

	if (d != NULL) {
		r = driver_for(d, aux) != NULL;
		free(d, M_DEVBUF, sizeof(*d));
	}
	/* (a driver written for this kernel goes before) */
	return (r);
}

static void
fbd_attach(struct device *parent, struct device *self, void *aux)
{
	fb_device_t d = (fb_device_t)self;
	int e;

	if (driver_for(d, aux) == NULL)
		return;
	printf(": %s\n", d->desc[0] != '\0' ? d->desc : d->mod->driver->name);
	d->unit = next_unit(d->mod->driver->name);
	snprintf(d->name, sizeof(d->name), "%s%d", d->mod->driver->name, d->unit);
	d->root.low = ~0ULL;
	d->res = malloc(FB_RESOURCES * sizeof(*d->res), M_DEVBUF, M_WAITOK | M_ZERO);
	d->softc = malloc(MAX(d->mod->driver->size, 1), M_DEVBUF, M_WAITOK | M_ZERO);
	pci_set_powerstate(PC(d), TAG(d), PCI_PMCSR_STATE_D0);
	pci_conf_write(PC(d), TAG(d), PCI_COMMAND_STATUS_REG, (pci_conf_read(PC(d), TAG(d), PCI_COMMAND_STATUS_REG) & 0xffff) | PCI_COMMAND_MEM_ENABLE);
	if ((e = call(d, "device_attach")) != 0) {
		printf("%s: cannot be started: error %d\n", d->name, e);
		return;
	}
	d->attached = 1;
	for (e = 0; e < nitems(cards); e++)
		if (cards[e] == NULL) {
			cards[e] = d;
			break;
		}
}

static int
fbd_detach(struct device *self, int flags)
{
	fb_device_t d = (fb_device_t)self;
	int e;

	if (d->attached && (e = call(d, "device_detach")) != 0)
		return (e);
	d->attached = 0;
	for (e = 0; e < nitems(cards); e++)
		if (cards[e] == d)
			cards[e] = NULL;
	free(d->softc, M_DEVBUF, 0);
	free(d->res, M_DEVBUF, 0);
	return (0);
}

void fb_if_power(fb_device_t, int);

static int
fbd_activate(struct device *self, int act)
{
	fb_device_t d = (fb_device_t)self;

	if (!d->attached)
		return (0);
	if (act == DVACT_QUIESCE) {
		fb_if_power(d, 0);
		if (fb_method(d, "device_suspend") != NULL)
			call(d, "device_suspend");
		fb_pci_save(d, 0);
	} else if (act == DVACT_WAKEUP) {
		fb_pci_save(d, 1);
		if (fb_method(d, "device_resume") != NULL)
			call(d, "device_resume");
		fb_if_power(d, 1);
	} else if (act == DVACT_POWERDOWN && fb_method(d, "device_shutdown") != NULL) {
		call(d, "device_shutdown");
	}
	return (0);
}

static const struct cfattach fbd_ca = { sizeof(struct fb_device), fbd_match, fbd_attach, fbd_detach, fbd_activate };
static struct cfdriver fbd_cd = { NULL, NULL, DV_IFNET };

static int
inits(int when)
{
	const struct fb_init *const *i;
	int e;

	for (i = fb_inits; *i != NULL; i++) {
		if ((*i)->when != when)
			continue;
		if ((*i)->fn != NULL)
			(*(*i)->fn)((*i)->arg);
		else if ((e = (*(*i)->event)(NULL, 1, (*i)->arg)) != 0)	/* MOD_LOAD */
			return (e);
	}
	return (0);
}

int
fb_start(void)
{
	const struct fb_module *const *m;
	int n;

	static long loc[] = { -1, -1 };
	static short no_parents[] = { -1 };
	static struct freetnu_cfimage im;
	static char name[16];

	/* (OpenBSD's name for it is the driver's; the driver may have others below itself) */
	strlcpy(name, fb_family, sizeof(name));
	fbd_cd.cd_name = name;
	im.cf.cf_attach = &fbd_ca;
	im.cf.cf_driver = &fbd_cd;
	im.cf.cf_fstate = FSTATE_STAR;
	im.cf.cf_loc = loc;
	im.cf.cf_parents = no_parents;
	im.parent = "pci";
	if ((n = inits(0)) != 0)
		return (-n);
	for (m = fb_modules; *m != NULL; m++)
		if ((*m)->event != NULL && (n = (*(*m)->event)(NULL, 1, NULL)) != 0)
			return (-n);
	freetnu_config_image(&im);
	n = freetnu_pci_probe_class(PCI_CLASS_NETWORK);
	inits(1);
	return (n);
}
