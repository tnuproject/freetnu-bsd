/* What the files of this directory know of each other. */
#ifndef _LXWLAN_CORE_H
#define _LXWLAN_CORE_H

#include <sys/types.h>

struct device;
struct pci_driver;
struct usb_driver;

/* made by tools/mkwlan.py for each image */
extern const char lx_family[];			/* "rtw88" */
#define LX_MORE	8				/* drivers that lx_inits brings */
extern struct pci_driver *lx_pci_drivers[];	/* NULL at the end */
extern struct usb_driver *lx_usb_drivers[];
extern const int lx_pci_room, lx_usb_room;	/* so many go in */
extern int (*const lx_inits[])(void);

extern int lx_debug;
int	lx_work_start(void);
int	lx_irq_number(void);
void	lx_irq_done(int);
void	*lx_pci_irq(unsigned int, int (*)(void *), void *);
void	 lx_pci_irq_off(void *);
int	lx_pci_start(void);			/* how many devices were taken */
int	lx_usb_start(void);
struct dev_pm_ops;
int	lx_net_power(struct device *, const struct dev_pm_ops *, int);
void	lxn_power(struct device *, int);

extern int lx_starts_anew;	/* a driver goes, but only to come again */
void	 lxn_park_end(void);
#endif
