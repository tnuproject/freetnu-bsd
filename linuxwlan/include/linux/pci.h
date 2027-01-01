#ifndef _LINUX_PCI_H
#define _LINUX_PCI_H

#include <sys/param.h>
#include <sys/systm.h>
#include <machine/bus.h>
#include <dev/pci/pcireg.h>
#include <dev/pci/pcivar.h>
#include <dev/pci/pcidevs.h>
#include <uvm/uvm_extern.h>

#include <linux/device.h>
#include <linux/io.h>
#include <linux/ioport.h>
#include <linux/kobject.h>
#include <linux/dma-mapping.h>
#include <linux/mod_devicetable.h>
#include <linux/interrupt.h>

struct pci_dev;
struct pci_bus { unsigned char number; int domain_nr; struct pci_dev *self; };

#define LX_VECTORS	4		/* of MSI-X, for one card */
struct pci_dev {
	union {
		struct device	 dev;
		struct lx_device lx;
	};
	struct pci_attach_args	 pa;
	struct pci_bus		*bus, _bus;
	unsigned int		 devfn;
	uint16_t		 vendor, device;
	uint16_t		 subsystem_vendor, subsystem_device;
	uint8_t			 revision;
	uint32_t		 class;
	unsigned int		 irq;
	int			 msi_enabled, msix_enabled;	/* (the second: how many) */
	struct { unsigned int irq; int entry; } vec[LX_VECTORS];
	int			 saved_aspm;
	struct {
		bus_space_tag_t	 t;
		bus_space_handle_t h;
		bus_addr_t	 base;
		bus_size_t	 size;
		void		*va;
	} bar[6];
	struct pci_dev		*bridge;
	const struct pci_device_id *id;
	struct pci_driver	*driver;
};
#define to_pci_dev(d)		container_of(d, struct pci_dev, dev)
#define pci_name(p)		((p)->dev.dv_xname)
#define pci_domain_nr(b)	((b)->domain_nr)
#define PCI_ANY_ID		(uint16_t)(~0U)
#define PCI_DEVICE(v, d)	.vendor = (v), .device = (d), .subvendor = PCI_ANY_ID, .subdevice = PCI_ANY_ID
#define PCI_DEVICE_SUB(v, d, a, b) .vendor = (v), .device = (d), .subvendor = (a), .subdevice = (b)
#define PCI_VDEVICE(v, d)	.vendor = PCI_VENDOR_ID_##v, .device = (d), .subvendor = PCI_ANY_ID, .subdevice = PCI_ANY_ID, .class = 0, .class_mask = 0
#define PCI_VENDOR_ID_REALTEK	0x10ec
#define PCI_VENDOR_ID_ATHEROS	0x168c
#define PCI_VENDOR_ID_QCOM	0x17cb
#define PCI_VENDOR_ID_MEDIATEK	0x14c3
#define PCI_VENDOR_ID_ATTANSIC	0x1969
#define PCI_VENDOR_ID_QMI	0x1a32
#define PCI_VENDOR_ID_UBIQUITI	0x0777
#define PCI_VENDOR_ID_ITTIM	0x0b48
#define PCI_VENDOR_ID_AZWAVE	0x1a3b
#define PCI_VENDOR_ID_FOXCONN	0x105b
#define PCI_VENDOR_ID_SAMSUNG	0x144d
#define PCI_VENDOR_ID_ASUSTEK	0x1043
#define PCI_VENDOR_ID_DELL	0x1028
#define PCI_VENDOR_ID_HP	0x103c
#define PCI_VENDOR_ID_LENOVO	0x17aa
#define PCI_VENDOR_ID_INTEL	0x8086
#define PCI_VENDOR_ID_AMD	0x1022
#define PCI_VENDOR_ID_ASMEDIA	0x1b21

#ifndef PCI_DEVFN
#define PCI_DEVFN(d, f)		((d) << 3 | (f))
#define PCI_SLOT(x)		((x) >> 3)
#define PCI_FUNC(x)		((x) & 7)
#endif
typedef int pci_power_t;
typedef int pci_ers_result_t;
#define PCI_ERS_RESULT_NONE		0
#define PCI_ERS_RESULT_NEED_RESET	1
#define PCI_ERS_RESULT_RECOVERED	2
#define PCI_ERS_RESULT_DISCONNECT	3
typedef int pci_channel_state_t;
#define pci_channel_io_normal		1
#define pci_channel_io_frozen		2
#define pci_channel_io_perm_failure	3
struct pci_error_handlers {
	pci_ers_result_t (*error_detected)(struct pci_dev *, pci_channel_state_t);
	pci_ers_result_t (*slot_reset)(struct pci_dev *);
	void		 (*resume)(struct pci_dev *);
};
struct pci_driver {
	const char		 *name;
	const struct pci_device_id *id_table;
	int			(*probe)(struct pci_dev *, const struct pci_device_id *);
	void			(*remove)(struct pci_dev *);
	void			(*shutdown)(struct pci_dev *);
	const struct pci_error_handlers *err_handler;
	struct device_driver	  driver;
	int			(*suspend)(struct pci_dev *, pm_message_t);	/* (or in driver.pm) */
	int			(*resume)(struct pci_dev *);
};
/* The build makes the list of a module's drivers from these (tools/mkwlan.py). */
#define module_pci_driver(d)	extern struct pci_driver lx_pci_##d __attribute__((alias(#d)))
int	lx_pci_register(struct pci_driver *);
#define pci_register_driver(d)	lx_pci_register(d)
#define pci_unregister_driver(d) do { } while (0)

#define PCI_D0			0
#define PCI_D1			1
#define PCI_D2			2
#define PCI_D3hot		3
#define PCI_D3cold		4
#define PCI_VENDOR_ID		PCI_ID_REG
#define PCI_COMMAND		PCI_COMMAND_STATUS_REG
#define PCI_COMMAND_INTX_DISABLE PCI_COMMAND_INTERRUPT_DISABLE
#define PCI_COMMAND_MASTER	PCI_COMMAND_MASTER_ENABLE
#define PCI_COMMAND_MEMORY	PCI_COMMAND_MEM_ENABLE
#define PCI_CACHE_LINE_SIZE	0x0c
#define PCI_LATENCY_TIMER	0x0d
#define PCI_REVISION_ID		0x08
#define PCI_SUBSYSTEM_ID	0x2e
#define PCI_CAP_ID_EXP		PCI_CAP_PCIEXPRESS
#define PCI_CAP_ID_PM		PCI_CAP_PWRMGMT
#define PCI_CAP_ID_MSI		PCI_CAP_MSI
#define PCI_EXP_DEVCAP		0x04
#define  PCI_EXP_DEVCAP_FLR	0x10000000
#define PCI_EXP_DEVCTL		0x08
#define  PCI_EXP_DEVCTL_BCR_FLR	0x8000
#define PCI_EXP_DEVCTL_READRQ	0x7000
#define PCI_EXP_DEVCTL_RELAX_EN	0x0010
#define PCI_EXP_LNKCAP		0x0c
#define  PCI_EXP_DEVSTA_TRPND	0x0020
#define PCI_EXP_LNKCTL		0x10
#define PCI_EXP_LNKCTL_ASPMC	0x0003
#define PCI_EXP_LNKCTL_ASPM_L0S	0x0001
#define PCI_EXP_LNKCTL_ASPM_L1	0x0002
#define PCI_EXP_LNKCTL_RCB	0x0008
#define PCI_EXP_LNKCTL_CCC	0x0040
#define PCI_EXP_LNKCTL_ES	0x0080
#define PCI_EXP_LNKCTL_CLKREQ_EN 0x0100
#define PCI_EXP_LNKSTA		0x12
#define PCI_EXP_LNKSTA_CLS	0x000f
#define PCI_EXP_LNKSTA_CLS_2_5GB 1
#define PCI_EXP_LNKSTA_CLS_5_0GB 2
#define PCI_EXP_LNKSTA_CLS_8_0GB 3
#define PCI_EXP_LNKSTA_CLS_16_0GB 4
#define PCI_EXP_LNKSTA_NLW	0x03f0
#define PCI_EXP_DEVCTL2		0x28
#define PCI_EXP_DEVCTL2_COMP_TIMEOUT 0x000f
#define PCI_EXP_DEVCTL2_COMP_TMOUT_DIS 0x0010
#define PCI_EXP_DEVCTL2_LTR_EN	0x0400
#define PCI_EXP_LNKCTL2		0x30
#define PCI_EXP_LNKCTL2_TLS	0x000f
#define PCI_EXT_CAP_ID_ERR	0x01
#define PCI_ERR_ROOT_COMMAND	0x2c
#define PCI_ERR_ROOT_ERR_SRC	0x34
#define PCI_BASE_ADDRESS_0	0x10
#define PCI_BASE_ADDRESS_MEM_TYPE_64 0x04
#define PCI_EXT_CAP_ID_L1SS	0x1e
#define PCI_L1SS_CTL1		0x08
#define PCI_L1SS_CTL1_L1SS_MASK	0x0000000f
#define PCI_IRQ_INTX		1
#define PCI_IRQ_LEGACY		1
#define PCI_IRQ_MSI		2
#define PCI_IRQ_MSIX		4
#define PCI_IRQ_ALL_TYPES	7
#define PCIE_LINK_STATE_L0S	1
#define PCIE_LINK_STATE_L1	2
#define PCIE_LINK_STATE_CLKPM	4

int	pci_enable_device(struct pci_dev *);
#define pci_enable_device_mem(p)	pci_enable_device(p)
void	pci_disable_device(struct pci_dev *);
void	pci_set_master(struct pci_dev *);
void	pci_clear_master(struct pci_dev *);
int	pci_set_power_state(struct pci_dev *, pci_power_t);
void __iomem *pci_iomap(struct pci_dev *, int, unsigned long);
void	pci_iounmap(struct pci_dev *, void __iomem *);
int	pci_alloc_irq_vectors(struct pci_dev *, unsigned int, unsigned int, unsigned int);
void	pci_free_irq_vectors(struct pci_dev *);
int	pci_read_config_dword(struct pci_dev *, int, u32 *);
int	pci_read_config_word(struct pci_dev *, int, u16 *);
int	pci_read_config_byte(struct pci_dev *, int, u8 *);
int	pci_write_config_dword(struct pci_dev *, int, u32);
int	pci_write_config_word(struct pci_dev *, int, u16);
int	pci_write_config_byte(struct pci_dev *, int, u8);
int	pci_find_capability(struct pci_dev *, int);
int	pci_find_ext_capability(struct pci_dev *, int);
int	pcie_capability_read_word(struct pci_dev *, int, u16 *);
int	pcie_capability_read_dword(struct pci_dev *, int, u32 *);
int	pcie_capability_write_word(struct pci_dev *, int, u16);
int	pcie_capability_clear_and_set_word(struct pci_dev *, int, u16, u16);
unsigned long pci_resource_len(struct pci_dev *, int);
struct pci_dev *pci_upstream_bridge(struct pci_dev *);
void	pcie_aspm_off(struct pci_dev *);
#define pcie_capability_set_word(p, r, s)	pcie_capability_clear_and_set_word(p, r, 0, s)
#define pcie_capability_clear_word(p, r, c)	pcie_capability_clear_and_set_word(p, r, c, 0)
#define pci_pcie_cap(p)			pci_find_capability(p, PCI_CAP_PCIEXPRESS)
#define pci_is_pcie(p)			(pci_pcie_cap(p) != 0)
#define pci_get_drvdata(p)		dev_get_drvdata(&(p)->dev)
#define pci_set_drvdata(p, v)		dev_set_drvdata(&(p)->dev, v)
#define pci_request_regions(p, n)	0
#define pci_release_regions(p)		do { } while (0)
#define pci_request_region(p, b, n)	0
#define pci_release_region(p, b)	do { } while (0)
#define pci_resource_start(p, b)	((p)->bar[b].base)
#define pci_resource_flags(p, b)	0
#define pcim_enable_device(p)		pci_enable_device(p)
#define pcim_iomap_regions(p, m, n)	lx_pcim_iomap(p, m)
#define pcim_iomap_region(p, b, n)	({ void *v_ = pci_iomap(p, b, 0); v_ ? v_ : ERR_PTR(-ENOMEM); })
#define pcim_iomap(p, b, n)		pci_iomap(p, b, n)
#define pcim_request_all_regions(p, n)	0
int	lx_pcim_iomap(struct pci_dev *, int);
void __iomem * const *pcim_iomap_table(struct pci_dev *);
#define pci_irq_vector(p, n)		((int)(p)->irq)
#define pci_enable_msi(p)		(pci_alloc_irq_vectors(p, 1, 1, PCI_IRQ_MSI) < 0)
#define pci_disable_msi(p)		pci_free_irq_vectors(p)
#define pci_dev_msi_enabled(p)		((p)->msi_enabled || (p)->msix_enabled)
struct msix_entry { u32 vector; u16 entry; };
int	pci_enable_msix_range(struct pci_dev *, struct msix_entry *, int, int);
void	pci_disable_msix(struct pci_dev *);
#define pci_msi_vec_count(p)		1
#define pci_save_state(p)		0
#define pci_restore_state(p)		do { } while (0)
#define pci_enable_wake(p, s, e)	0
#define pci_pme_capable(p, s)		false
#define pci_wake_from_d3(p, e)		0
#define pci_disable_link_state(p, s)	(pcie_aspm_off(p), 0)
#define pci_choose_state(p, s)		(0)
#define pci_disable_link_state_locked(p, s) pcie_aspm_off(p)
#define pci_enable_link_state(p, s)	0
#define pcie_aspm_enabled(p)		true
#define pci_dev_present(l)		0
#define pci_match_id(l, p)		((p)->id)
#define pci_get_device(v, d, f)		((struct pci_dev *)NULL)
#define pci_dev_get(p)			(p)
/* (the firmware or the kernel has done it: an address whose lower half is zero is one, above 4 GB) */
#define pci_assign_resource(p, b)	(pci_resource_start(p, b) != 0 ? 0 : -ENODEV)
#define pcie_find_root_port(p)		pci_upstream_bridge(p)
#define pci_device_is_present(p)	({ u16 v_; pci_read_config_word(p, 0, &v_); v_ != 0xffff; })
#define pci_dev_put(p)			do { } while (0)
#define pci_channel_offline(p)		0
int	pci_reset_function(struct pci_dev *);
#define pci_stop_and_remove_bus_device_locked(p) do { } while (0)
#define pci_lock_rescan_remove()	do { } while (0)
#define pci_unlock_rescan_remove()	do { } while (0)

const char *lx_acpi_oem(void);

#endif
