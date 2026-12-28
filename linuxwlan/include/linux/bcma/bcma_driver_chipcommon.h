/* The core that all of Broadcom's chips have: GPIOs, clocks, power (own/brcmsmac/bus.c). */
#ifndef _LINUX_BCMA_DRIVER_CC_H
#define _LINUX_BCMA_DRIVER_CC_H

#define BCMA_CC_CHIPCTL		0x0028
#define BCMA_CC_PMU_CTL		0x0600
#define BCMA_CC_PMU_CTL_PLL_UPD	0x00000400

#define bcma_cc_read32(cc, r)		bcma_read32((cc)->core, r)
#define bcma_cc_write32(cc, r, v)	bcma_write32((cc)->core, r, v)
#define bcma_cc_mask32(cc, r, keep)	bcma_mask32((cc)->core, r, keep)
#define bcma_cc_set32(cc, r, bits)	bcma_set32((cc)->core, r, bits)

u32	bcma_chipco_gpio_control(struct bcma_drv_cc *, u32, u32);
u32	bcma_chipco_get_alp_clock(struct bcma_drv_cc *);
void	bcma_chipco_pll_write(struct bcma_drv_cc *, u32, u32);
void	bcma_chipco_pll_maskset(struct bcma_drv_cc *, u32, u32, u32);
void	bcma_chipco_chipctl_maskset(struct bcma_drv_cc *, u32, u32, u32);
void	bcma_chipco_regctl_maskset(struct bcma_drv_cc *, u32, u32, u32);
void	bcma_pmu_spuravoid_pllupdate(struct bcma_drv_cc *, int);

#endif
