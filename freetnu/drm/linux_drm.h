/*
 * What the drivers taken from Linux (fromlinux/) share: the part of a driver
 * that OpenBSD writes by hand for each of its own.
 */
#ifndef _FREETNU_LINUX_DRM_H_
#define _FREETNU_LINUX_DRM_H_

struct backlight_device;
struct device;
struct drm_device;
struct pci_attach_args;
struct pci_dev;
struct rasops_info;

/* one per card, inside the driver's softc */
struct linux_card {
	struct linux_card	*next;
	struct device		*dev;		/* the softc */
	struct pci_dev		*pdev;
	struct drm_device	*drm;
	struct rasops_info	*ro;
	struct backlight_device	*backlight;
	struct pci_attach_args	*pa;		/* the driver keeps its own copy */
	void			*irq;
};

/* is this the card the firmware set the screen up on? */
int	linux_card_primary(struct pci_attach_args *);
struct linux_card *linux_card_of(struct device *);
void	linux_card_add(struct linux_card *);
/* `handler` gets `arg`; 0 or an errno */
int	linux_card_interrupt(struct linux_card *, int (*handler)(void *), void *arg);
/* the text console, the backlight of a laptop's screen */
void	linux_card_console(struct linux_card *);

#endif
