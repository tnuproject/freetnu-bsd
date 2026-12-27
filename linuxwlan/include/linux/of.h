/* The description of a board by its firmware's device tree: a PC has none. */
#ifndef _LINUX_OF_H
#define _LINUX_OF_H
#include <linux/types.h>
#include <linux/err.h>
#define of_node			dv_cfdata
#define device_node		cfdata
#define of_node_put(n)		do { } while (0)
#define of_node_get(n)		(n)
#define of_get_child_by_name(n, c)			((struct device_node *)NULL)
#define of_get_property(n, p, l)			((const void *)NULL)
#define of_property_read_bool(n, p)			(false)
#define of_property_present(n, p)			(false)
#define of_property_read_u8(n, p, o)			((void)(o), -EINVAL)
#define of_property_read_u32(n, p, o)			((void)(o), -EINVAL)
#define of_property_read_u8_array(n, p, o, l)		((void)(o), -EINVAL)
#define of_property_read_u32_array(n, p, o, l)		((void)(o), -EINVAL)
#define of_property_read_string(n, p, o)		((void)(o), -EINVAL)
#define of_property_read_string_index(n, p, i, o)	((void)(o), -EINVAL)
#define of_property_count_strings(n, p)			(-EINVAL)
#define of_device_is_available(n)			(true)
#define of_device_is_compatible(n, s)			(false)
#define of_machine_is_compatible(s)			(false)
struct property { const char *name; int length; void *value; };
#define of_find_property(n, p, l)			((struct property *)NULL)
#define of_prop_next_string(p, s)			((const char *)NULL)
#define of_get_next_child(n, c)				((struct device_node *)NULL)
#define for_each_child_of_node(n, c)			for ((c) = NULL; (c) != NULL; )
#define of_get_mac_address(n, a)			(-ENODEV)
#define of_match_ptr(p)					NULL
#endif
