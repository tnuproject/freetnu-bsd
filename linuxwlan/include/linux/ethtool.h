#ifndef _LX_LINUX_ETHTOOL_H
#define _LX_LINUX_ETHTOOL_H
#include <linux/types.h>
struct ethtool_stats { u32 cmd, n_stats; u64 data[]; };
#define ETH_GSTRING_LEN 32
#define ETH_SS_STATS 1
#endif
