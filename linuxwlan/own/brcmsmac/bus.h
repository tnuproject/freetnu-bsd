/* What the files of this directory know of each other. */
#ifndef _OWN_BRCMSMAC_BUS_H
#define _OWN_BRCMSMAC_BUS_H
#include <linux/bcma/bcma.h>

struct chipcregs;
#define CC(r)		offsetof(struct chipcregs, r)

int	bcma_sprom_get(struct bcma_bus *);		/* sprom.c */
void	bcma_pcie_attach(struct bcma_bus *);		/* pcie.c */
void	bcma_pcie_setup(struct bcma_bus *);
#endif
