/*
 * Ours: what FreeBSD's <linux/ieee80211.h> takes from FreeBSD itself.
 */
#ifndef _LINUX_LX80211_H
#define _LINUX_LX80211_H

#include <sys/param.h>
#include <sys/systm.h>
#include <net80211/ieee80211.h>

/* FreeBSD's form of it: a condition and what printf would say. Our own files use OpenBSD's. */
#ifdef KASSERT
#undef KASSERT
#endif
#define KASSERT(c, ...)	do { if (__predict_false(!(c))) panic("%s: %s", __func__, #c); } while (0)
#define __DECONST(t, v)	((t)(unsigned long)(const void *)(v))
#define CACHE_LINE_SIZE	64
#undef nitems
#define nitems(a)	(sizeof(a) / sizeof((a)[0]))
#define ETHTOOL_FWVERS_LEN 32
#define htole16_const(x) (x)

#define IMPROVE(...)	do { } while (0)
#define TODO(...)	do { static int t_; if (!t_) { t_ = 1; printf("wlan: %s is not written\n", __func__); } } while (0)
#define UNIMPLEMENTED	TODO()

#endif
