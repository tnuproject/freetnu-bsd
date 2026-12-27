#ifndef _LINUX_SPRINTF_H
#define _LINUX_SPRINTF_H
/* Linux's formats (%pM and the like) are in core/kpi.c */
#include <linux/printk.h>
char	*lx_kasprintf(int, const char *, ...);
char	*lx_kvasprintf(int, const char *, va_list);
#define kasprintf	lx_kasprintf
#define kvasprintf	lx_kvasprintf
#define vscnprintf(b, n, f, a)	({ int n_ = (n), r_ = lx_vsnprintf((b), n_, (f), (a)); r_ >= n_ ? max(n_ - 1, 0) : r_; })
#endif
