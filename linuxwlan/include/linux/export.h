#ifndef _LINUX_EXPORT_H
#define _LINUX_EXPORT_H
#define EXPORT_SYMBOL(x)		struct lx_nothing
#define EXPORT_SYMBOL_GPL(x)		struct lx_nothing
#define EXPORT_SYMBOL_NS(x, n)		struct lx_nothing
#define EXPORT_SYMBOL_NS_GPL(x, n)	struct lx_nothing
#endif
