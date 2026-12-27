/*
 * What wireless drivers need of <linux/netdevice.h>: polling (NAPI, in
 * core/irq.c) and the pretended network device that a poll belongs to.
 */
#ifndef _LINUX_NETDEVICE_H
#define _LINUX_NETDEVICE_H

#include <sys/task.h>
#include <linux/types.h>
#include <linux/kernel.h>
#include <linux/bitops.h>
#include <linux/list.h>
#include <linux/device.h>
#include <linux/skbuff.h>
#include <linux/if_ether.h>
#include <linux/rcupdate.h>
#include <linux/slab.h>
#include <linux/workqueue.h>

#define NETDEV_TX_OK	0
#define NETDEV_TX_BUSY	16
typedef int netdev_tx_t;
#define NAPI_POLL_WEIGHT 64
#define IFNAMSIZ	16
#define NETIF_F_RXCSUM	(1ULL << 0)
#define NETIF_F_IP_CSUM	(1ULL << 1)
#define NETIF_F_IPV6_CSUM (1ULL << 2)
#define NETIF_F_SG	(1ULL << 3)
#define NETIF_F_HW_CSUM	(1ULL << 4)
#define NETIF_F_TSO	(1ULL << 5)
#define NETIF_F_TSO6	(1ULL << 6)
#define NETIF_F_HW_TC	(1ULL << 7)
#define NETIF_F_HIGHDMA	(1ULL << 8)
#define NETIF_F_CSUM_MASK (NETIF_F_IP_CSUM | NETIF_F_IPV6_CSUM | NETIF_F_HW_CSUM)
#define NETIF_F_GSO_SOFTWARE 0

struct netdev_hw_addr { struct list_head list; unsigned char addr[ETH_ALEN]; };
struct netdev_hw_addr_list { struct list_head list; int count; };
#define netdev_hw_addr_list_for_each(a, l) list_for_each_entry(a, &(l)->list, list)
#define netdev_hw_addr_list_count(l)	((l)->count)

struct net_device {
	char		 name[IFNAMSIZ];
	unsigned char	 dev_addr[ETH_ALEN];
	netdev_features_t features;
	struct device	 dev;
	struct list_head napis;
	bool		 threaded;
	void		*priv;
};
enum tc_setup_type { TC_SETUP_BLOCK, TC_SETUP_FT };
struct net_device_path_ctx;
struct net_device_path;

struct napi_struct {
	struct list_head  dev_list, rx_list;
	struct net_device *dev;
	int		(*poll)(struct napi_struct *, int);
	int		  weight;
	unsigned int	  state;	/* NAPI_ below */
	struct task	  task;
	int		  rx_count;
};
#define NAPI_ON		1	/* enabled */
#define NAPI_WANTED	2	/* the poll is to run (again) */
#define NAPI_RUNS	4
#define NAPI_DONE	8	/* the poll said that it was finished */

struct net_device *lx_alloc_netdev(size_t);
void	free_netdev(struct net_device *);
#define alloc_netdev_dummy(n)	lx_alloc_netdev(n)
#define alloc_netdev(n, ...)	lx_alloc_netdev(n)
#define netdev_priv(d)		((d)->priv)
#define init_dummy_netdev(d)	INIT_LIST_HEAD(&(d)->napis)
#define netdev_name(d)		((d)->name)

void	netif_napi_add(struct net_device *, struct napi_struct *, int (*)(struct napi_struct *, int));
void	netif_napi_del(struct napi_struct *);
void	napi_enable(struct napi_struct *);
void	napi_disable(struct napi_struct *);
bool	napi_schedule(struct napi_struct *);
bool	napi_complete_done(struct napi_struct *, int);
void	napi_synchronize(struct napi_struct *);
#define netif_napi_add_tx(d, n, p)	netif_napi_add(d, n, p)
#define netif_napi_add_weight(d, n, p, w) netif_napi_add(d, n, p)
#define netif_threaded_enable(d)	do { } while (0)
#define napi_complete(n)		napi_complete_done(n, 0)
#define napi_schedule_irqoff(n)		napi_schedule(n)
#define __napi_schedule(n)		napi_schedule(n)
#define napi_schedule_prep(n)		true
#define napi_is_scheduled(n)		(((n)->state & NAPI_WANTED) != 0)
#define napi_reschedule(n)		napi_schedule(n)
#define napi_gro_receive(n, s)		kfree_skb(s)
#define napi_gro_flush(n, o)		do { } while (0)
#define netif_receive_skb(s)		kfree_skb(s)
#define netif_receive_skb_list(l)	do { } while (0)
#define netif_rx(s)			kfree_skb(s)
#define netif_device_detach(d)		do { } while (0)
#define netif_device_attach(d)		do { } while (0)
#define netif_carrier_on(d)		do { } while (0)
#define netif_carrier_off(d)		do { } while (0)
#define dev_set_threaded(d, t)		0
#define netdev_rx_queue_index(q)	0
#define dev_net(d)			NULL
#define rtnl_lock()			do { } while (0)
#define rtnl_unlock()			do { } while (0)
#define ASSERT_RTNL()			do { } while (0)
#define netdev_rss_key_fill(p, n)	get_random_bytes(p, n)
#define synchronize_net()		synchronize_rcu()

/* Memory for buffers that arrive (page_frag, page_pool): core/skbuff.c. */
struct page_frag_cache { int unused; };
void	*lx_frag_alloc(unsigned int);
void	 lx_frag_free(void *);
#define page_frag_alloc(c, n, g)	lx_frag_alloc(n)
#define netdev_alloc_frag(n)		lx_frag_alloc(n)
#define napi_alloc_frag(n)		lx_frag_alloc(n)
#define skb_free_frag(p)		lx_frag_free(p)
#define page_frag_free(p)		lx_frag_free(p)
#define page_frag_cache_drain(c)	do { } while (0)

#endif
