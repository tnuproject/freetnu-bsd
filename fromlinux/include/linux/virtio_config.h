/*
 * FreeTNU: the other half of linux/virtio.h: features, configuration
 * registers, memory that the host shares. BSD 2-Clause license, see LICENSE.
 */
#ifndef _LINUX_VIRTIO_CONFIG_H
#define _LINUX_VIRTIO_CONFIG_H

#include <linux/virtio.h>
#include <uapi/linux/virtio_config.h>

struct pci_attach_args;

#define VIRTIO_MAX_QUEUES	2

struct virtio_shm_region {
	u64	addr;
	u64	len;
};

struct virtqueue_info {
	const char	*name;
	void		(*callback)(struct virtqueue *);
};

struct virtio_device {
	void			*priv;
	u64			features;
	/* told when the configuration registers changed */
	void			(*config_changed)(struct virtio_device *);
	/* it broke the rules, or is silent: nothing is asked of it any more */
	bool			broken;
	const char		*why;
	/* it did not confirm a reset: memory that it knows stays its own */
	bool			stuck;

	/* the rest is virtio_core.c's */
	struct pci_attach_args	*pa;
	const char		*name;
	volatile uint8_t	*common, *notify, *isr, *config;
	size_t			notify_len, config_len;
	uint32_t		notify_mult;
	void			*irq[2];
	bool			msix;
	struct virtqueue	vqs[VIRTIO_MAX_QUEUES];
	unsigned int		nvqs;
};

/* find the registers of the device; 0 or an errno */
int	virtio_open(struct virtio_device *, struct pci_attach_args *,
	    const char *name);
/* reset it and agree on features: those of `want' that it has */
int	virtio_negotiate(struct virtio_device *, u64 want);
int	virtio_interrupts(struct virtio_device *);
void	virtio_interrupts_end(struct virtio_device *);
int	virtio_find_vqs(struct virtio_device *, unsigned int n,
	    struct virtqueue *vqs[], struct virtqueue_info[], void *);
/* after another reset and negotiation: the same queues, empty */
int	virtio_restart_vqs(struct virtio_device *);
void	virtio_del_vqs(struct virtio_device *);
void	virtio_device_ready(struct virtio_device *);
/* (it is not after a suspend to RAM) */
bool	virtio_device_is_ready(struct virtio_device *);
/* false: it does not say that it stopped, so it may still use memory */
bool	virtio_reset_device(struct virtio_device *);
bool	virtio_get_shm_region(struct virtio_device *, struct virtio_shm_region *,
	    u8 id);
void	virtio_break(struct virtio_device *, const char *why);
/* is the device asking to be reset? */
bool	virtio_needs_reset(struct virtio_device *);

void	virtio_config_read(struct virtio_device *, size_t at, void *, size_t);
void	virtio_config_write(struct virtio_device *, size_t at, const void *,
	    size_t);

#define virtio_cread_le(vdev, type, member, ptr)			\
	virtio_config_read(vdev, offsetof(type, member), ptr,		\
	    sizeof(((type *)0)->member))
#define virtio_cwrite_le(vdev, type, member, ptr)			\
	virtio_config_write(vdev, offsetof(type, member), ptr,		\
	    sizeof(((type *)0)->member))

static inline bool
virtio_has_feature(const struct virtio_device *vdev, unsigned int bit)
{
	return (vdev->features >> bit) & 1;
}

/* memory is named by its physical address: there is no IOMMU for it here */
static inline bool
virtio_has_dma_quirk(const struct virtio_device *vdev)
{
	return true;
}

#endif
