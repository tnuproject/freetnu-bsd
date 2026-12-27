/* What happens when an image with a wireless driver of Linux's is loaded. */
#include "../include/lx.h"
#include <linux/pci.h>
#include <freetnu.h>
#include "core.h"

int kmod_init(void);

int
kmod_init(void)
{
	int i, e, taken;

	lx_debug = freetnu_option("wlandebug");
	e = lx_work_start();
	if (e != 0)
		return (e);
	for (i = 0; lx_inits[i] != NULL; i++)
		if ((e = lx_inits[i]()) != 0)
			printf("%s: a part of the driver does not start: error %d\n", lx_family, e);
	taken = lx_pci_start() + lx_usb_start();
	if (taken == 0 && lx_debug)
		printf("%s: no device for it yet\n", lx_family);
	/* it stays, for what is plugged in later */
	return (0);
}

/* Before the machine sleeps, and when it is awake: `pm' is what the driver has for it. */
int
lx_net_power(struct device *self, const struct dev_pm_ops *pm, int on)
{
	int e = 0;

	if (on && pm != NULL && pm->resume != NULL)
		e = pm->resume(self);
	if (e != 0)
		printf("%s: it does not wake up: error %d\n", dev_name(self), e);
	lxn_power(self, on);
	if (!on && pm != NULL && pm->suspend != NULL && (e = pm->suspend(self)) != 0)
		printf("%s: it does not go to sleep: error %d\n", dev_name(self), e);
	return (0);
}
