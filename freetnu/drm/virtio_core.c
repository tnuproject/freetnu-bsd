/*
 * The virtio transport under the drivers taken from Linux: modern PCI
 * devices, split queues, one table of descriptors for each request. Written
 * from the virtio specification 1.2 (the numbers in the comments are its
 * sections). kernel/src/drivers/virtio is the same for the Rust drivers,
 * which wait for one request at a time.
 *
 * The device is a program on the host, and it can be wrong: whatever it
 * writes is checked before it is used. A device that breaks the rules is
 * given up (virtio_break); its driver finds that out when it asks for the
 * next answer, and resets it.
 *
 * All of this runs with the kernel lock held.
 */
#include <sys/param.h>
#include <sys/systm.h>
#include <sys/malloc.h>

#include <machine/bus.h>
#include <dev/pci/pcireg.h>
#include <dev/pci/pcivar.h>

#include <linux/virtio_config.h>
#include <uapi/linux/virtio_pci.h>

#include <freetnu.h>

/* a queue of 256 is all QEMU has, and its tables just fill a page */
#define QUEUE_MAX	256
#define SMALL		8	/* a request of this many pieces needs no page */

struct virtio_slot {
	void		*data;		/* NULL: free */
	paddr_t		page;		/* of the table, if it is a long one */
	uint32_t	room;		/* bytes the device may write */
	uint16_t	next;
};

#define COMMON(v, field)						\
	(*(volatile __typeof__(((struct virtio_pci_common_cfg *)0)->field) *) \
	    ((v)->common + offsetof(struct virtio_pci_common_cfg, field)))

void
virtio_break(struct virtio_device *v, const char *why)
{
	if (v->broken)
		return;
	v->broken = true;
	v->why = why;
	printf("%s: the host %s: the device is given up\n", v->name, why);
}

/* ---- finding the registers (4.1.4) ---- */

static uint8_t
conf8(struct virtio_device *v, int at)
{
	return (pci_conf_read(v->pa->pa_pc, v->pa->pa_tag, at & ~3) >>
	    ((at & 3) * 8));
}

/*
 * The first capability of a kind (and number) that lies inside its BAR: the
 * device lists them in the order it prefers. Returns its place or 0.
 */
static int
find_cap(struct virtio_device *v, int kind, int id, uint64_t *start,
    uint64_t *len)
{
	pci_chipset_tag_t pc = v->pa->pa_pc;
	pcitag_t tag = v->pa->pa_tag;
	bus_addr_t base;
	bus_size_t size;
	pcireg_t type;
	int at, bar, n, is64;

	if ((pci_conf_read(pc, tag, PCI_COMMAND_STATUS_REG) &
	    PCI_STATUS_CAPLIST_SUPPORT) == 0)
		return (0);
	at = conf8(v, PCI_CAPLISTPTR_REG) & 0xfc;
	for (n = 0; n < 48 && at >= 0x40; n++, at = conf8(v, at + 1) & 0xfc) {
		if (conf8(v, at) != PCI_CAP_VENDSPEC ||
		    conf8(v, at + VIRTIO_PCI_CAP_CFG_TYPE) != kind ||
		    at + conf8(v, at + VIRTIO_PCI_CAP_LEN) > 256 ||
		    conf8(v, at + VIRTIO_PCI_CAP_LEN) < 16 ||
		    (id >= 0 && conf8(v, at + 5) != id))
			continue;
		is64 = kind == VIRTIO_PCI_CAP_SHARED_MEMORY_CFG;
		if (is64 && conf8(v, at + VIRTIO_PCI_CAP_LEN) < 24)
			continue;
		*start = (uint32_t)pci_conf_read(pc, tag,
		    at + VIRTIO_PCI_CAP_OFFSET);
		*len = (uint32_t)pci_conf_read(pc, tag,
		    at + VIRTIO_PCI_CAP_LENGTH);
		if (is64) {
			*start |= (uint64_t)pci_conf_read(pc, tag, at + 16)
			    << 32;
			*len |= (uint64_t)pci_conf_read(pc, tag, at + 20) << 32;
		}
		bar = conf8(v, at + VIRTIO_PCI_CAP_BAR);
		if (bar > 5 || *len == 0)
			continue;
		bar = PCI_MAPREG_START + bar * 4;
		type = pci_mapreg_type(pc, tag, bar);
		if (PCI_MAPREG_TYPE(type) != PCI_MAPREG_TYPE_MEM ||
		    pci_mapreg_info(pc, tag, bar, type, &base, &size, NULL))
			continue;
		if (base == 0 || *start > size || *len > size - *start)
			continue;
		*start += base;
		return (at);
	}
	return (0);
}

static volatile uint8_t *
map_cap(struct virtio_device *v, int kind, size_t least, size_t most,
    size_t *lenp, int *atp)
{
	uint64_t start, len;
	int at = find_cap(v, kind, -1, &start, &len);

	if (at == 0 || len < least)
		return (NULL);
	/* nothing in the specification comes near `most' */
	len = MIN(len, most);
	if (lenp != NULL)
		*lenp = len;
	if (atp != NULL)
		*atp = at;
	return (freetnu_map_device(start, len, 0));
}

int
virtio_open(struct virtio_device *v, struct pci_attach_args *pa,
    const char *name)
{
	pcireg_t csr;
	int at = 0;

	memset(v, 0, sizeof(*v));
	v->pa = pa;
	v->name = name;
	csr = pci_conf_read(pa->pa_pc, pa->pa_tag, PCI_COMMAND_STATUS_REG);
	pci_conf_write(pa->pa_pc, pa->pa_tag, PCI_COMMAND_STATUS_REG,
	    (csr & 0xffff) | PCI_COMMAND_MEM_ENABLE |
	    PCI_COMMAND_MASTER_ENABLE);

	v->common = map_cap(v, VIRTIO_PCI_CAP_COMMON_CFG,
	    sizeof(struct virtio_pci_common_cfg), PAGE_SIZE, NULL, NULL);
	v->notify = map_cap(v, VIRTIO_PCI_CAP_NOTIFY_CFG, 2, 1 << 20,
	    &v->notify_len, &at);
	v->isr = map_cap(v, VIRTIO_PCI_CAP_ISR_CFG, 1, PAGE_SIZE, NULL, NULL);
	v->config = map_cap(v, VIRTIO_PCI_CAP_DEVICE_CFG, 1, PAGE_SIZE,
	    &v->config_len, NULL);
	if (v->common == NULL || v->notify == NULL || v->isr == NULL ||
	    v->config == NULL) {
		printf("%s: no virtio 1.x registers\n", name);
		return (ENXIO);
	}
	v->notify_mult = pci_conf_read(pa->pa_pc, pa->pa_tag,
	    at + VIRTIO_PCI_NOTIFY_CAP_MULT);
	return (0);
}

bool
virtio_get_shm_region(struct virtio_device *v, struct virtio_shm_region *r,
    u8 id)
{
	return (find_cap(v, VIRTIO_PCI_CAP_SHARED_MEMORY_CFG, id, &r->addr,
	    &r->len) != 0);
}

/* ---- status and features (3.1.1) ---- */

static uint8_t
status(struct virtio_device *v)
{
	return (COMMON(v, device_status));
}

static void
status_add(struct virtio_device *v, uint8_t bits)
{
	COMMON(v, device_status) = status(v) | bits;
}

bool
virtio_reset_device(struct virtio_device *v)
{
	int ms;

	COMMON(v, device_status) = 0;
	v->stuck = false;
	for (ms = 0; status(v) != 0; ms++) {
		if (ms == 2000) {
			v->stuck = v->broken = true;
			v->why = "does not reset the device";
			printf("%s: the host does not reset the device\n",
			    v->name);
			return (false);
		}
		if (freetnu_can_sleep())
			tsleep_nsec(&nowake, PVM, "vioreset", MSEC_TO_NSEC(1));
		else
			delay(1000);
	}
	return (true);
}

bool
virtio_needs_reset(struct virtio_device *v)
{
	/* (all ones: it is not there any more) */
	return ((status(v) & VIRTIO_CONFIG_S_NEEDS_RESET) != 0);
}

int
virtio_negotiate(struct virtio_device *v, u64 want)
{
	u64 has;

	v->features = 0;
	if (!virtio_reset_device(v))
		return (EIO);
	status_add(v, VIRTIO_CONFIG_S_ACKNOWLEDGE);
	status_add(v, VIRTIO_CONFIG_S_DRIVER);
	COMMON(v, device_feature_select) = 0;
	has = COMMON(v, device_feature);
	COMMON(v, device_feature_select) = 1;
	has |= (u64)COMMON(v, device_feature) << 32;
	if ((has >> VIRTIO_F_VERSION_1 & 1) == 0) {
		status_add(v, VIRTIO_CONFIG_S_FAILED);
		return (ENXIO);
	}
	/* addresses are physical ones either way, and the order is a PC's */
	has &= want | 1ULL << VIRTIO_F_VERSION_1 |
	    1ULL << VIRTIO_RING_F_INDIRECT_DESC |
	    1ULL << VIRTIO_F_ACCESS_PLATFORM | 1ULL << VIRTIO_F_ORDER_PLATFORM;
	COMMON(v, guest_feature_select) = 0;
	COMMON(v, guest_feature) = has;
	COMMON(v, guest_feature_select) = 1;
	COMMON(v, guest_feature) = has >> 32;
	status_add(v, VIRTIO_CONFIG_S_FEATURES_OK);
	if ((status(v) & VIRTIO_CONFIG_S_FEATURES_OK) == 0 ||
	    (has >> VIRTIO_RING_F_INDIRECT_DESC & 1) == 0) {
		status_add(v, VIRTIO_CONFIG_S_FAILED);
		return (ENXIO);
	}
	v->features = has;
	v->broken = false;
	return (0);
}

void
virtio_device_ready(struct virtio_device *v)
{
	status_add(v, VIRTIO_CONFIG_S_DRIVER_OK);
}

bool
virtio_device_is_ready(struct virtio_device *v)
{
	return ((status(v) & VIRTIO_CONFIG_S_DRIVER_OK) != 0);
}

/* ---- the device's own registers (4.1.4.6): 1, 2, 4 or 8 bytes ---- */

void
virtio_config_read(struct virtio_device *v, size_t at, void *to, size_t len)
{
	uint32_t part[2];
	uint8_t gen;
	int tries;

	memset(to, 0, len);
	if (at + len > v->config_len || len > 8)
		return;
	/* the host may change them while they are read: a counter tells */
	for (tries = 0; tries < 16; tries++) {
		gen = COMMON(v, config_generation);
		switch (len) {
		case 1:
			*(uint8_t *)to = v->config[at];
			break;
		case 2:
			*(uint16_t *)to = *(volatile uint16_t *)&v->config[at];
			break;
		default:
			part[0] = *(volatile uint32_t *)&v->config[at];
			if (len == 8)
				part[1] =
				    *(volatile uint32_t *)&v->config[at + 4];
			memcpy(to, part, len);
		}
		if (gen == COMMON(v, config_generation))
			return;
	}
}

void
virtio_config_write(struct virtio_device *v, size_t at, const void *from,
    size_t len)
{
	if (at + len > v->config_len || len != 4)
		return;
	*(volatile uint32_t *)&v->config[at] = *(const uint32_t *)from;
}

/* ---- interrupts ---- */

static int
queue_intr(void *arg)
{
	struct virtio_device *v = arg;
	unsigned int i;

	for (i = 0; i < v->nvqs; i++)
		if (v->vqs[i].vr.used->idx != v->vqs[i].used)
			v->vqs[i].callback(&v->vqs[i]);
	return (1);
}

static int
config_intr(void *arg)
{
	struct virtio_device *v = arg;

	if (v->config_changed != NULL)
		v->config_changed(v);
	return (1);
}

/* one line for both, perhaps shared with another device: reading says why */
static int
line_intr(void *arg)
{
	struct virtio_device *v = arg;
	uint8_t why = *v->isr;

	if (why & VIRTIO_PCI_ISR_CONFIG)
		config_intr(v);
	if (why & 1)
		queue_intr(v);
	return (why != 0);
}

int
virtio_interrupts(struct virtio_device *v)
{
	struct pci_attach_args *pa = v->pa;
	pci_intr_handle_t ih;
	pcireg_t r;
	int at;

	if (pci_intr_map_msix(pa, 1, &ih) == 0) {
		v->irq[1] = pci_intr_establish(pa->pa_pc, ih, IPL_TTY,
		    queue_intr, v, v->name);
		if (v->irq[1] != NULL && pci_intr_map_msix(pa, 0, &ih) == 0)
			v->irq[0] = pci_intr_establish(pa->pa_pc, ih, IPL_TTY,
			    config_intr, v, v->name);
		if (v->irq[0] != NULL) {
			v->msix = true;
			return (0);
		}
		virtio_interrupts_end(v);
	}
	/* a device whose MSI-X is on does not use its line */
	if (pci_get_capability(pa->pa_pc, pa->pa_tag, PCI_CAP_MSIX, &at, &r))
		pci_conf_write(pa->pa_pc, pa->pa_tag, at,
		    r & ~PCI_MSIX_MC_MSIXE);
	if (pci_intr_map(pa, &ih) != 0)
		return (ENXIO);
	r = pci_conf_read(pa->pa_pc, pa->pa_tag, PCI_COMMAND_STATUS_REG);
	pci_conf_write(pa->pa_pc, pa->pa_tag, PCI_COMMAND_STATUS_REG,
	    r & 0xffff & ~PCI_COMMAND_INTERRUPT_DISABLE);
	v->irq[0] = pci_intr_establish(pa->pa_pc, ih, IPL_TTY, line_intr, v,
	    v->name);
	return (v->irq[0] != NULL ? 0 : ENXIO);
}

void
virtio_interrupts_end(struct virtio_device *v)
{
	int i;

	for (i = 0; i < nitems(v->irq); i++) {
		if (v->irq[i] != NULL)
			pci_intr_disestablish(v->pa->pa_pc, v->irq[i]);
		v->irq[i] = NULL;
	}
	v->msix = false;
}

/* ---- queues (2.7, 4.1.5.1.3) ---- */

/* The memory of a queue: the three parts of the ring, a page for each, and a
 * short table for every place. */
#define RING_BYTES(n)	(3 * PAGE_SIZE + (n) * SMALL * sizeof(struct vring_desc))
CTASSERT(QUEUE_MAX * sizeof(struct vring_desc) <= PAGE_SIZE);
CTASSERT(QUEUE_MAX * sizeof(struct vring_used_elem) + 6 <= PAGE_SIZE);

static int
vq_alloc(struct virtqueue *vq, unsigned int size)
{
	char *va;

	vq->ring_pages = atop(round_page(RING_BYTES(size)));
	vq->ring = freetnu_contig_alloc(vq->ring_pages, 1, ~0ULL);
	if (vq->ring == 0)
		return (ENOMEM);
	vq->slots = malloc(size * sizeof(*vq->slots), M_DEVBUF,
	    M_WAITOK | M_CANFAIL | M_ZERO);
	if (vq->slots == NULL) {
		freetnu_contig_free(vq->ring, vq->ring_pages);
		vq->ring = 0;
		return (ENOMEM);
	}
	va = freetnu_phystov(vq->ring);
	vq->size = vq->vr.num = size;
	vq->vr.desc = (void *)va;
	vq->vr.avail = (void *)(va + PAGE_SIZE);
	vq->vr.used = (void *)(va + 2 * PAGE_SIZE);
	vq->small = (void *)(va + 3 * PAGE_SIZE);
	while (vq->nspare < nitems(vq->spare) && (vq->spare[vq->nspare] =
	    freetnu_contig_alloc(1, 1, ~0ULL)) != 0)
		vq->nspare++;
	/* with none at all a long request might wait for ever */
	return (vq->nspare > 0 ? 0 : ENOMEM);
}

static void
vq_clear(struct virtqueue *vq)
{
	unsigned int i;

	memset(freetnu_phystov(vq->ring), 0, 3 * PAGE_SIZE);
	for (i = 0; i < vq->size; i++) {
		KASSERT(vq->slots[i].data == NULL);
		vq->slots[i].next = i + 1;
	}
	vq->free_head = 0;
	vq->num_free = vq->size;
	vq->avail = vq->published = vq->used = 0;
}

/* hand it to the device */
static int
vq_program(struct virtio_device *v, struct virtqueue *vq)
{
	size_t bell;

	vq_clear(vq);
	COMMON(v, msix_config) = v->msix ? 0 : VIRTIO_MSI_NO_VECTOR;
	COMMON(v, queue_select) = vq->index;
	if (COMMON(v, queue_size) < vq->size)
		return (ENXIO);
	COMMON(v, queue_size) = vq->size;
	COMMON(v, queue_msix_vector) = v->msix ? 1 : VIRTIO_MSI_NO_VECTOR;
	/* it answers "none" when it cannot */
	if (v->msix && (COMMON(v, queue_msix_vector) != 1 ||
	    COMMON(v, msix_config) != 0))
		return (ENXIO);
	COMMON(v, queue_desc_lo) = vq->ring;
	COMMON(v, queue_desc_hi) = vq->ring >> 32;
	COMMON(v, queue_avail_lo) = vq->ring + PAGE_SIZE;
	COMMON(v, queue_avail_hi) = (vq->ring + PAGE_SIZE) >> 32;
	COMMON(v, queue_used_lo) = vq->ring + 2 * PAGE_SIZE;
	COMMON(v, queue_used_hi) = (vq->ring + 2 * PAGE_SIZE) >> 32;
	bell = (size_t)COMMON(v, queue_notify_off) * v->notify_mult;
	if (bell + 2 > v->notify_len || (bell & 1) != 0)
		return (ENXIO);
	vq->doorbell = (volatile uint16_t *)(v->notify + bell);
	COMMON(v, queue_enable) = 1;
	return (COMMON(v, queue_enable) == 1 ? 0 : ENXIO);
}

int
virtio_find_vqs(struct virtio_device *v, unsigned int n,
    struct virtqueue *vqs[], struct virtqueue_info info[], void *unused)
{
	struct virtqueue *vq;
	unsigned int i, size;
	int error;

	if (n > nitems(v->vqs) || n > COMMON(v, num_queues))
		return (-ENXIO);
	for (i = 0; i < n; i++) {
		vq = &v->vqs[i];
		vq->vdev = v;
		vq->index = i;
		vq->name = info[i].name;
		vq->callback = info[i].callback;
		COMMON(v, queue_select) = i;
		size = MIN(COMMON(v, queue_size), QUEUE_MAX);
		/* the largest power of two */
		while (size & (size - 1))
			size &= size - 1;
		error = size < 4 ? ENXIO : vq_alloc(vq, size);
		v->nvqs = i + (vq->slots != NULL);
		if (error == 0)
			error = vq_program(v, vq);
		if (error != 0) {
			printf("%s: no %s queue (error %d)\n", v->name,
			    vq->name, error);
			virtio_del_vqs(v);
			return (-error);
		}
		vqs[i] = vq;
	}
	return (0);
}

int
virtio_restart_vqs(struct virtio_device *v)
{
	unsigned int i;
	int error;

	for (i = 0; i < v->nvqs; i++)
		if ((error = vq_program(v, &v->vqs[i])) != 0)
			return (error);
	return (0);
}

void
virtio_del_vqs(struct virtio_device *v)
{
	struct virtqueue *vq;
	bool stopped;

	/* what it may still write to is not given back */
	stopped = virtio_reset_device(v);
	while (v->nvqs > 0) {
		vq = &v->vqs[--v->nvqs];
		if (!stopped)
			continue;
		while (virtqueue_detach_unused_buf(vq) != NULL)
			;
		while (vq->nspare > 0)
			freetnu_contig_free(vq->spare[--vq->nspare], 1);
		free(vq->slots, M_DEVBUF, vq->size * sizeof(*vq->slots));
		freetnu_contig_free(vq->ring, vq->ring_pages);
		memset(vq, 0, sizeof(*vq));
	}
}

/* ---- requests ---- */

unsigned int
virtqueue_max_pieces(struct virtqueue *vq)
{
	return (vq->size);
}

/*
 * The physically contiguous pieces of one list, written to `d' if there is
 * one. Neighbours are merged.
 */
static unsigned int
pieces(struct scatterlist *sg, struct vring_desc *d, uint16_t flags,
    uint32_t *bytes)
{
	unsigned int n = 0;
	uint64_t pa, end = 0;
	size_t left, len;
	char *va;

	for (; sg != NULL; sg = sg_next(sg)) {
		va = (char *)sg->dma_address;
		for (left = sg->length; left > 0; left -= len, va += len) {
			if (sg->__page != NULL) {
				pa = VM_PAGE_TO_PHYS(sg->__page) + sg->offset;
				len = left;
			} else {
				len = MIN(left, PAGE_SIZE -
				    ((vaddr_t)va & PAGE_MASK));
				pa = freetnu_vtophys(va);
				KASSERT(pa != 0);
			}
			if (n == 0 || pa != end) {
				if (d != NULL) {
					d[n].addr = pa;
					d[n].len = 0;
					d[n].flags = flags;
				}
				n++;
			}
			if (d != NULL)
				d[n - 1].len += len;
			if (bytes != NULL)
				*bytes += len;
			end = pa + len;
		}
	}
	return (n);
}

unsigned int
virtqueue_pieces(struct scatterlist *sgs[], unsigned int n)
{
	unsigned int i, all = 0;

	for (i = 0; i < n; i++)
		all += pieces(sgs[i], NULL, 0, NULL);
	return (all);
}

static bool
fill_spare(struct virtqueue *vq)
{
	while (vq->nspare < nitems(vq->spare) && (vq->spare[vq->nspare] =
	    freetnu_contig_alloc(1, 1, ~0ULL)) != 0)
		vq->nspare++;
	return (vq->nspare > 0);
}

bool
virtqueue_room(struct virtqueue *vq, unsigned int n)
{
	return (vq->num_free > 0 && (n <= SMALL || fill_spare(vq)));
}

int
virtqueue_add_sgs(struct virtqueue *vq, struct scatterlist *sgs[],
    unsigned int out, unsigned int in, void *data, gfp_t gfp)
{
	struct virtio_slot *s;
	struct vring_desc *d;
	unsigned int i, n, id;
	paddr_t table;

	KASSERT(data != NULL);
	if (vq->vdev->broken)
		return (-EIO);
	n = virtqueue_pieces(sgs, out + in);
	if (n == 0 || n > vq->size)
		return (-E2BIG);
	if (!virtqueue_room(vq, n))
		return (-ENOSPC);

	id = vq->free_head;
	KASSERT(id < vq->size);
	s = &vq->slots[id];
	KASSERT(s->data == NULL);
	if (n <= SMALL) {
		s->page = 0;
		d = &vq->small[id * SMALL];
		table = vq->ring + 3 * PAGE_SIZE +
		    id * SMALL * sizeof(struct vring_desc);
	} else {
		s->page = table = vq->spare[--vq->nspare];
		d = freetnu_phystov(table);
	}
	s->room = 0;
	for (i = n = 0; i < out + in; i++)
		n += pieces(sgs[i], &d[n], i < out ? 0 : VRING_DESC_F_WRITE,
		    i < out ? NULL : &s->room);
	for (i = 0; i + 1 < n; i++) {
		d[i].flags |= VRING_DESC_F_NEXT;
		d[i].next = i + 1;
	}
	d[n - 1].next = 0;

	vq->vr.desc[id].addr = table;
	vq->vr.desc[id].len = n * sizeof(struct vring_desc);
	vq->vr.desc[id].flags = VRING_DESC_F_INDIRECT;
	vq->vr.desc[id].next = 0;
	vq->vr.avail->ring[vq->avail & (vq->size - 1)] = id;
	vq->avail++;
	s->data = data;
	vq->free_head = s->next;
	vq->num_free--;
	return (0);
}

/* the device may look at them now; does it want to be told? */
bool
virtqueue_kick_prepare(struct virtqueue *vq)
{
	if (vq->avail == vq->published || vq->vdev->broken)
		return (false);
	membar_producer();
	*(volatile uint16_t *)&vq->vr.avail->idx = vq->avail;
	vq->published = vq->avail;
	membar_sync();
	return ((*(volatile uint16_t *)&vq->vr.used->flags &
	    VRING_USED_F_NO_NOTIFY) == 0);
}

bool
virtqueue_notify(struct virtqueue *vq)
{
	if (vq->vdev->broken)
		return (false);
	*vq->doorbell = vq->index;
	return (true);
}

static void *
release(struct virtqueue *vq, unsigned int id)
{
	struct virtio_slot *s = &vq->slots[id];
	void *data = s->data;

	if (s->page != 0) {
		if (vq->vdev->stuck)
			;	/* it may still read it */
		else if (vq->nspare < nitems(vq->spare))
			vq->spare[vq->nspare++] = s->page;
		else
			freetnu_contig_free(s->page, 1);
		s->page = 0;
	}
	s->data = NULL;
	s->next = vq->free_head;
	vq->free_head = id;
	vq->num_free++;
	return (data);
}

void *
virtqueue_get_buf(struct virtqueue *vq, unsigned int *len)
{
	struct vring_used_elem e;
	uint16_t idx = *(volatile uint16_t *)&vq->vr.used->idx;

	if (idx == vq->used || vq->vdev->broken)
		return (NULL);
	/* never more answers than there are questions */
	if ((uint16_t)(idx - vq->used) > vq->size - vq->num_free) {
		virtio_break(vq->vdev, "answered more than it was asked");
		return (NULL);
	}
	membar_consumer();
	/* read once: the host may write to it again */
	e = *(volatile struct vring_used_elem *)
	    &vq->vr.used->ring[vq->used & (vq->size - 1)];
	if (e.id >= vq->size || vq->slots[e.id].data == NULL) {
		virtio_break(vq->vdev, "answered what it was not asked");
		return (NULL);
	}
	if (e.len > vq->slots[e.id].room) {
		virtio_break(vq->vdev, "says it wrote more than there was "
		    "room for");
		return (NULL);
	}
	vq->used++;
	*len = e.len;
	return (release(vq, e.id));
}

void
virtqueue_disable_cb(struct virtqueue *vq)
{
	*(volatile uint16_t *)&vq->vr.avail->flags = VRING_AVAIL_F_NO_INTERRUPT;
}

/* false: something was answered in the meantime */
bool
virtqueue_enable_cb(struct virtqueue *vq)
{
	*(volatile uint16_t *)&vq->vr.avail->flags = 0;
	membar_sync();
	return (vq->vdev->broken ||
	    *(volatile uint16_t *)&vq->vr.used->idx == vq->used);
}

void *
virtqueue_detach_unused_buf(struct virtqueue *vq)
{
	unsigned int i;

	for (i = 0; i < vq->size; i++)
		if (vq->slots != NULL && vq->slots[i].data != NULL)
			return (release(vq, i));
	return (NULL);
}
