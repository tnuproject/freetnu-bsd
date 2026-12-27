/* What a card would tell about its temperature: nobody reads it here. */
#ifndef _LX_HWMON_SYSFS_H
#define _LX_HWMON_SYSFS_H
#include <linux/device.h>
#include <linux/sysfs.h>
struct attribute_group;
#define ATTRIBUTE_GROUPS(n)	static const struct attribute_group *n##_groups[] __unused = { NULL }
struct sensor_device_attribute { struct { struct attribute attr; } dev_attr; int index; };
#define to_sensor_dev_attr(a)	((struct sensor_device_attribute *)(a))
#define LX_SENSOR(n, f, i)	static void *const n##_f __unused = (void *)(f); static struct sensor_device_attribute sensor_dev_attr_##n __unused = { .index = i }
#define SENSOR_DEVICE_ATTR(n, m, r, w, i) LX_SENSOR(n, r, i)
#define SENSOR_DEVICE_ATTR_RO(n, f, i) LX_SENSOR(n, f##_show, i)
#define devm_hwmon_device_register_with_groups(d, n, p, g) ((struct device *)NULL)
#endif
