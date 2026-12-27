#ifndef _LINUX_PRINTK_H
#define _LINUX_PRINTK_H

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/stdarg.h>

struct va_format { const char *fmt; va_list *va; };

#define KERN_SOH	""
#define KERN_EMERG	"\0010"
#define KERN_ALERT	"\0011"
#define KERN_CRIT	"\0012"
#define KERN_ERR	"\0013"
#define KERN_WARNING	"\0014"
#define KERN_NOTICE	"\0015"
#define KERN_INFO	"\0016"
#define KERN_DEBUG	"\0017"
#define KERN_CONT	"\001c"

/* Linux's formats too: %pM, %pV, %*ph, %ps. */
int	lx_vsnprintf(char *, size_t, const char *, va_list);
int	lx_snprintf(char *, size_t, const char *, ...);
int	lx_scnprintf(char *, size_t, const char *, ...);
void	lx_printk(const char *, ...);
#define printk(...)		lx_printk(__VA_ARGS__)
#define scnprintf		lx_scnprintf

#ifndef pr_fmt
#define pr_fmt(fmt) fmt
#endif
#define pr_err(f, ...)		lx_printk(KERN_ERR pr_fmt(f), ##__VA_ARGS__)
#define pr_crit			pr_err
#define pr_warn(f, ...)		lx_printk(KERN_WARNING pr_fmt(f), ##__VA_ARGS__)
#define pr_notice(f, ...)	lx_printk(KERN_NOTICE pr_fmt(f), ##__VA_ARGS__)
#define pr_info(f, ...)		lx_printk(KERN_INFO pr_fmt(f), ##__VA_ARGS__)
#define pr_debug(f, ...)	lx_printk(KERN_DEBUG pr_fmt(f), ##__VA_ARGS__)
#define pr_cont(f, ...)		lx_printk(KERN_CONT f, ##__VA_ARGS__)
#define no_printk(f, ...)	({ if (0) lx_printk(f, ##__VA_ARGS__); 0; })
#define printk_once(...)	({ static int o_; if (!o_) { o_ = 1; lx_printk(__VA_ARGS__); } })
#define pr_warn_once(f, ...)	printk_once(KERN_WARNING pr_fmt(f), ##__VA_ARGS__)
#define pr_info_once(f, ...)	printk_once(KERN_INFO pr_fmt(f), ##__VA_ARGS__)
#define pr_err_once(f, ...)	printk_once(KERN_ERR pr_fmt(f), ##__VA_ARGS__)
#define pr_warn_ratelimited	pr_warn
#define pr_err_ratelimited	pr_err
#define pr_info_ratelimited	pr_info
#define printk_ratelimit()	1
#define dump_stack()		do { } while (0)

enum { DUMP_PREFIX_NONE, DUMP_PREFIX_ADDRESS, DUMP_PREFIX_OFFSET };
int	hex_dump_to_buffer(const void *, size_t, int, int, char *, size_t, bool);
#define print_hex_dump(l, p, t, w, g, b, n, a)		do { } while (0)
#define print_hex_dump_bytes(p, t, b, n)		do { } while (0)
#define print_hex_dump_debug(p, t, w, g, b, n, a)	do { } while (0)

#endif
