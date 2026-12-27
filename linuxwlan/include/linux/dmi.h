#ifndef _LINUX_DMI_H
#define _LINUX_DMI_H
#include <linux/mod_devicetable.h>
#ifndef __initconst
#define __initconst
#endif
const struct dmi_system_id *lx_dmi_first_match(const struct dmi_system_id *);
#define dmi_first_match(l)	lx_dmi_first_match(l)
#define dmi_check_system(l)	(lx_dmi_first_match(l) != NULL)
#define dmi_get_system_info(f)	((const char *)NULL)
#define dmi_match(f, s)		false
struct dmi_header { u8 type, length; u16 handle; };
/* (says that nothing has been looked at) */
#define dmi_walk(f, d)		((void)(f), -ENXIO)
#endif
