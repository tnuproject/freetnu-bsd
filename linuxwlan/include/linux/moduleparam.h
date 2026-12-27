#ifndef _LINUX_MODULEPARAM_H
#define _LINUX_MODULEPARAM_H

/* The settings of a driver keep the values they are written with. */
#define MODULE_PARM_DESC(parm, desc)			struct lx_nothing
#define module_param(name, type, perm)			struct lx_nothing
#define module_param_named(name, value, type, perm)	struct lx_nothing
#define module_param_cb(name, ops, arg, perm)		struct lx_nothing
#define module_param_unsafe(name, type, perm)		struct lx_nothing
#define module_param_array(name, type, n, perm)		struct lx_nothing
#define module_param_string(name, string, len, perm)	struct lx_nothing

#endif
