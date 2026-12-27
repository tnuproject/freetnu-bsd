/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Realtek RTL8812AE, RTL8821AE and RTL8723BE: the bus of rtw88 for them.
 *
 * rtw88 has these chips, but only behind USB and SDIO; its pci.c is for the
 * later ones, which are told by an index how far a ring is filled. Here a ring
 * is a list of descriptors that belong to the card as long as their OWN bit is
 * set, and a transmit descriptor holds the description of the frame itself.
 *
 * How the card is found, started and served follows rtw88's pci.c:
 * Copyright(c) 2018-2019  Realtek Corporation
 *
 * What the bus side of the chips needs follows FreeBSD's r23be_init.c:
 * Copyright (c) 2026 Ahmad Khalifa <vexeduxr@FreeBSD.org>
 * Copyright (c) 2026 Mir Saheb Ali <mirsahebali@pm.me>
 */
#include <linux/module.h>
#include <linux/pci.h>
#include "../../rtw88/main.h"
#include "../../rtw88/pci.h"
#include "../../rtw88/reg.h"
#include "../../rtw88/tx.h"
#include "../../rtw88/rx.h"
#include "../../rtw88/fw.h"
#include "../../rtw88/ps.h"
#include "../../rtw88/debug.h"
#include "../../rtw88/mac.h"
#include "../../rtw88/rtw8812a.h"
#include "../../rtw88/rtw8821a.h"
#include "../../rtw88/rtw8723b.h"

/* where the rings are, and the bit that says "look at this one" */
static const struct { u16 desa, kick; } queues[] = {
	[RTW_TX_QUEUE_BK]	= { 0x338, BIT(0) },
	[RTW_TX_QUEUE_BE]	= { 0x330, BIT(1) },
	[RTW_TX_QUEUE_VI]	= { 0x328, BIT(2) },
	[RTW_TX_QUEUE_VO]	= { 0x320, BIT(3) },
	[RTW_TX_QUEUE_BCN]	= { 0x308, BIT(4) },
	[RTW_TX_QUEUE_MGMT]	= { 0x318, BIT(6) },
	[RTW_TX_QUEUE_HI0]	= { 0x310, BIT(7) },
};
#define QUEUES		ARRAY_SIZE(queues)
#define RX_DESA		0x340

#define PCI_STOP	(RTK_PCI_CTRL + 1)	/* a bit for each ring; all: no DMA */
#define PCI_DEBUG	0x353
#define PCI_DEBUG_ON	BIT(2)
#define PCI_DEBUG_HANGS	(BIT(1) | BIT(0))	/* sending, receiving */
#define RXDMA_CTRL	0x286
#define RXDMA_PAUSE	BIT(2)
#define PMC_DBG_CTRL2	0xcc
#define MAC_PHY_CTRL	0xf8

#define OWN		BIT(31)
#define RXD_LAST	BIT(30)
#define TXD_FIRST_SEG	BIT(27)

struct txd {
	struct rtw_tx_desc d;	/* d.w7's lower half is the length of the buffer */
	__le32 addr, addr_hi, next, next_hi, unused[2];
} __packed;
struct rxd {
	struct rtw_rx_desc d;
	__le32 addr, addr_hi;
} __packed;
static_assert(sizeof(struct txd) == 64 && sizeof(struct rxd) == 32);

/* what the chip says of the signal, up to three bytes to align, the frame */
#define RX_BUF		(PHY_STATUS_SIZE * 8 + 3 + IEEE80211_MAX_MPDU_LEN_VHT_11454)

struct tx_ring {
	struct txd *d;
	dma_addr_t dma;
	u32 len, wp, rp;
	struct sk_buff_head queue;	/* rp to wp */
	bool stopped;
};

struct rings {
	struct rtw_dev *rtwdev;
	struct pci_dev *pdev;
	void __iomem *mmap;
	u32 mmap_len;

	spinlock_t lock;	/* the rings, `running`, the mask of the interrupts */
	bool running, cold, napi_on;
	struct net_device *netdev;
	struct napi_struct napi;

	struct tx_ring tx[QUEUES];
	DECLARE_BITMAP(queued, QUEUES);
	struct rxd *rxd;
	dma_addr_t rx_dma;
	u32 rx_at;
	struct sk_buff *rx[RTK_MAX_RX_DESC_NUM];

	/* rtw88's description of the chip, with what is different on this bus */
	struct rtw_chip_info chip;
};
#define RINGS(rtwdev)	((struct rings *)(rtwdev)->priv)

#define IRQ_RX0		(IMR_ROK | IMR_RDU)
#define IRQ_TX0		(IMR_HIGHDOK | IMR_MGNTDOK | IMR_BKDOK | IMR_BEDOK | IMR_VIDOK | IMR_VODOK)
#define IRQ_RX1		IMR_RXFOVW

/*
 * rtw88 also writes registers that only the USB chips have, far behind the
 * end of this window.
 */
static bool
in_window(struct rings *r, u32 addr)
{
	return (addr < r->mmap_len);
}

static u8 rings_read8(struct rtw_dev *d, u32 a) { return (in_window(RINGS(d), a) ? readb(RINGS(d)->mmap + a) : 0); }
static u16 rings_read16(struct rtw_dev *d, u32 a) { return (in_window(RINGS(d), a) ? readw(RINGS(d)->mmap + a) : 0); }
static u32 rings_read32(struct rtw_dev *d, u32 a) { return (in_window(RINGS(d), a) ? readl(RINGS(d)->mmap + a) : 0); }
static void rings_write8(struct rtw_dev *d, u32 a, u8 v) { if (in_window(RINGS(d), a)) writeb(v, RINGS(d)->mmap + a); }
static void rings_write16(struct rtw_dev *d, u32 a, u16 v) { if (in_window(RINGS(d), a)) writew(v, RINGS(d)->mmap + a); }
static void rings_write32(struct rtw_dev *d, u32 a, u32 v) { if (in_window(RINGS(d), a)) writel(v, RINGS(d)->mmap + a); }

/* ---- the rings ---- */

static struct sk_buff *
tx_take(struct rings *r, struct tx_ring *t)
{
	struct sk_buff *skb = skb_dequeue(&t->queue);

	if (skb != NULL)
		dma_unmap_single(&r->pdev->dev, rtw_pci_get_tx_data(skb)->dma, skb->len, DMA_TO_DEVICE);
	return (skb);
}

/* Nothing in them: for a card that has been stopped. The lock is held, or nobody else is there. */
static void
rings_clear(struct rings *r)
{
	struct tx_ring *t;
	struct sk_buff *skb;
	int q, i;

	for (q = 0; q < QUEUES; q++) {
		t = &r->tx[q];
		while ((skb = tx_take(r, t)) != NULL)
			dev_kfree_skb_any(skb);
		memset(t->d, 0, t->len * sizeof(*t->d));
		for (i = 0; i < t->len; i++)
			t->d[i].next = cpu_to_le32(t->dma + (i + 1) % t->len * sizeof(*t->d));
		t->wp = t->rp = 0;
	}
	bitmap_zero(r->queued, QUEUES);
	r->rx_at = 0;
}

/* The buffer is the card's. */
static void
rx_give(struct rings *r, u32 i)
{
	struct rxd *d = &r->rxd[i];

	memset(&d->d.w1, 0, sizeof(d->d) - sizeof(d->d.w0));
	d->addr = cpu_to_le32(*(dma_addr_t *)r->rx[i]->cb);
	d->addr_hi = 0;
	wmb();
	WRITE_ONCE(d->d.w0, cpu_to_le32(OWN | (i == RTK_MAX_RX_DESC_NUM - 1 ? RXD_LAST : 0) | RX_BUF));
}

static void
rings_free(struct rings *r)
{
	struct device *dev = &r->pdev->dev;
	int i;

	for (i = 0; i < QUEUES; i++) {
		struct tx_ring *t = &r->tx[i];
		struct sk_buff *skb;

		if (t->d == NULL)
			continue;
		while ((skb = tx_take(r, t)) != NULL)
			dev_kfree_skb_any(skb);
		dma_free_coherent(dev, t->len * sizeof(*t->d), t->d, t->dma);
		t->d = NULL;
	}
	for (i = 0; i < RTK_MAX_RX_DESC_NUM && r->rx[i] != NULL; i++) {
		dma_unmap_single(dev, *(dma_addr_t *)r->rx[i]->cb, RX_BUF, DMA_FROM_DEVICE);
		dev_kfree_skb_any(r->rx[i]);
		r->rx[i] = NULL;
	}
	if (r->rxd != NULL)
		dma_free_coherent(dev, sizeof(*r->rxd) * RTK_MAX_RX_DESC_NUM, r->rxd, r->rx_dma);
	r->rxd = NULL;
}

static int
rings_alloc(struct rings *r)
{
	struct device *dev = &r->pdev->dev;
	dma_addr_t dma;
	int i;

	for (i = 0; i < QUEUES; i++) {
		struct tx_ring *t = &r->tx[i];

		skb_queue_head_init(&t->queue);
		t->len = max_num_of_tx_queue(i);
		if ((t->d = dma_alloc_coherent(dev, t->len * sizeof(*t->d), &t->dma, GFP_KERNEL)) == NULL)
			goto fail;
	}
	if ((r->rxd = dma_alloc_coherent(dev, sizeof(*r->rxd) * RTK_MAX_RX_DESC_NUM, &r->rx_dma, GFP_KERNEL)) == NULL)
		goto fail;
	for (i = 0; i < RTK_MAX_RX_DESC_NUM; i++) {
		struct sk_buff *skb = dev_alloc_skb(RX_BUF);

		if (skb == NULL)
			goto fail;
		dma = dma_map_single(dev, skb->data, RX_BUF, DMA_FROM_DEVICE);
		if (dma_mapping_error(dev, dma)) {
			dev_kfree_skb_any(skb);
			goto fail;
		}
		*(dma_addr_t *)skb->cb = dma;
		r->rx[i] = skb;
	}
	rings_clear(r);
	return (0);
fail:
	rings_free(r);
	return (-ENOMEM);
}

/* ---- the card's side of the bus ---- */

/*
 * A card that was cut off in the middle of a transfer (a computer that was
 * started again, another system before this one) does no more of them until
 * this part of it is reset.
 */
static void
dma_unhang(struct rtw_dev *rtwdev)
{
	u8 cr, paused, stop;
	bool on;

	if (!(rtw_read8(rtwdev, PCI_DEBUG) & PCI_DEBUG_ON)) {
		rtw_write8_set(rtwdev, PCI_DEBUG, PCI_DEBUG_ON);
		drm_msleep(100);
	}
	if (!(rtw_read8(rtwdev, PCI_DEBUG) & PCI_DEBUG_HANGS))
		return;
	rtw_info(rtwdev, "the card hangs in a transfer: reset\n");
	cr = rtw_read8(rtwdev, REG_CR);
	on = cr != 0 && cr != 0xea;
	rtw_write8_clr(rtwdev, REG_RSV_CTRL, BIT(1) | BIT(0));
	rtw_write8_set(rtwdev, PMC_DBG_CTRL2, BIT(2));
	paused = rtw_read8(rtwdev, RXDMA_CTRL) & RXDMA_PAUSE;
	rtw_write8_set(rtwdev, RXDMA_CTRL, RXDMA_PAUSE);
	stop = rtw_read8(rtwdev, PCI_STOP);
	rtw_write8(rtwdev, PCI_STOP, 0xff);
	if (on)
		rtw_write8(rtwdev, REG_CR, 0);
	rtw_write8_clr(rtwdev, REG_SYS_FUNC_EN + 1, BIT(0));
	rtw_write8_set(rtwdev, REG_SYS_FUNC_EN + 1, BIT(0));
	if (on)
		rtw_write8(rtwdev, REG_CR, 0xff);
	rtw_write8_set(rtwdev, MAC_PHY_CTRL + 2, BIT(1));
	/* (with the radio on, frames would come at once: rings_start() lets them) */
	if (!on) {
		if (!paused)
			rtw_write8_clr(rtwdev, RXDMA_CTRL, RXDMA_PAUSE);
		rtw_write8(rtwdev, PCI_STOP, stop);
	}
	rtw_write8_clr(rtwdev, PMC_DBG_CTRL2, BIT(2));
}

/* Before the card is switched on, and again when its firmware runs. */
static int
rings_setup(struct rtw_dev *rtwdev)
{
	struct rings *r = RINGS(rtwdev);
	int i;

	if (r->cold)
		dma_unhang(rtwdev);
	r->cold = false;
	rtw_write8(rtwdev, PCI_STOP, 0xff);
	rtw_write8_set(rtwdev, RTK_PCI_CTRL + 3, 0x77);
	spin_lock_bh(&r->lock);
	rings_clear(r);
	for (i = 0; i < RTK_MAX_RX_DESC_NUM; i++)
		rx_give(r, i);
	spin_unlock_bh(&r->lock);
	for (i = 0; i < QUEUES; i++)
		rtw_write32(rtwdev, queues[i].desa, r->tx[i].dma);
	rtw_write32(rtwdev, RX_DESA, r->rx_dma);
	rtw_write8(rtwdev, PCI_STOP, 0);
	return (0);
}

static void
irq_on(struct rtw_dev *rtwdev, bool rx)
{
	rtw_write32(rtwdev, RTK_PCI_HIMR0, IRQ_TX0 | (rx ? IRQ_RX0 : 0));
	rtw_write32(rtwdev, RTK_PCI_HIMR1, rx ? IRQ_RX1 : 0);
}

static void
irq_off(struct rtw_dev *rtwdev)
{
	rtw_write32(rtwdev, RTK_PCI_HIMR0, 0);
	rtw_write32(rtwdev, RTK_PCI_HIMR1, 0);
}

/* The last thing when the card is started: chip and firmware are ready. */
static int
rings_start(struct rtw_dev *rtwdev)
{
	struct rings *r = RINGS(rtwdev);

	rtw_write32(rtwdev, RTK_PCI_HISR0, 0xffffffff);
	rtw_write32(rtwdev, RTK_PCI_HISR1, 0xffffffff);
	rtw_write8_set(rtwdev, REG_FWIMR + 3, BIT(6));
	rtw_write16_set(rtwdev, REG_TXDMA_PQ_MAP, BIT_RXDMA_ARBBW_EN);
	rtw_write8(rtwdev, REG_PBP, u8_encode_bits(PBP_512, PBP_TX_MASK) | u8_encode_bits(PBP_128, PBP_RX_MASK));
	rtw_write32(rtwdev, REG_INT_MIG, 0);
	rtw_write32(rtwdev, REG_MCUTST_1, 0);
	rtw_write8(rtwdev, REG_MISC_CTRL, BIT(1) | BIT(0));
	if (rtwdev->chip->id == RTW_CHIP_TYPE_8723B)
		rtw_write8_set(rtwdev, REG_WL_BT_PWR_CTRL, BIT(3));
	rtw_write8_clr(rtwdev, REG_SYS_CFG1, BIT(7));

	if (!r->napi_on)
		napi_enable(&r->napi);
	r->napi_on = true;
	spin_lock_bh(&r->lock);
	r->running = true;
	irq_on(rtwdev, true);
	spin_unlock_bh(&r->lock);
	rtw_write8_clr(rtwdev, RXDMA_CTRL, RXDMA_PAUSE);
	rtw_write8(rtwdev, PCI_STOP, 0);
	return (0);
}

static void
rings_stop(struct rtw_dev *rtwdev)
{
	struct rings *r = RINGS(rtwdev);

	spin_lock_bh(&r->lock);
	r->running = false;
	irq_off(rtwdev);
	spin_unlock_bh(&r->lock);
	synchronize_irq(r->pdev->irq);
	if (r->napi_on) {
		napi_synchronize(&r->napi);
		napi_disable(&r->napi);
	}
	r->napi_on = false;

	/* what it is at is finished, nothing new is begun */
	rtw_write8(rtwdev, PCI_STOP, 0xff);
	drm_msleep(1);
	spin_lock_bh(&r->lock);
	rings_clear(r);
	spin_unlock_bh(&r->lock);
	r->cold = true;
}

static void rings_interface_cfg(struct rtw_dev *rtwdev) { }
/* The firmware's sleep between beacons is enough: these chips have no deeper one, and the link is as the computer set it. */
static void rings_deep_ps(struct rtw_dev *rtwdev, bool enter) { }
static void rings_link_ps(struct rtw_dev *rtwdev, bool enter) { }

/* ---- sending ---- */

static u8
qsel(struct sk_buff *skb, enum rtw_tx_queue_type q)
{
	switch (q) {
	case RTW_TX_QUEUE_BCN:	return (TX_DESC_QSEL_BEACON);
	case RTW_TX_QUEUE_MGMT:	return (TX_DESC_QSEL_MGMT);
	case RTW_TX_QUEUE_HI0:	return (TX_DESC_QSEL_HIGH);
	default:		return (skb->priority);
	}
}

static int
tx_put(struct rtw_dev *rtwdev, struct rtw_tx_pkt_info *info, struct sk_buff *skb, enum rtw_tx_queue_type q)
{
	struct rings *r = RINGS(rtwdev);
	struct tx_ring *t = &r->tx[q];
	struct rtw_tx_desc desc;
	struct sk_buff *old;
	struct txd *d;
	dma_addr_t dma;

	if (q != RTW_TX_QUEUE_BCN && avail_desc(t->wp, t->rp, t->len) == 0)
		return (-ENOSPC);

	/* rtw88 describes a frame in front of it; here that goes into the ring */
	memset(skb_push(skb, sizeof(desc)), 0, sizeof(desc));
	info->qsel = qsel(skb, q);
	rtw_tx_fill_tx_desc(rtwdev, info, skb);
	memcpy(&desc, skb->data, sizeof(desc));
	skb_pull(skb, sizeof(desc));

	dma = dma_map_single(&r->pdev->dev, skb->data, skb->len, DMA_TO_DEVICE);
	if (dma_mapping_error(&r->pdev->dev, dma))
		return (-EBUSY);

	spin_lock_bh(&r->lock);
	/* (the page before this one: nothing says when it is out, but the next one waits for it) */
	if (q == RTW_TX_QUEUE_BCN && (old = tx_take(r, t)) != NULL)
		dev_kfree_skb_any(old);
	rtw_pci_get_tx_data(skb)->dma = dma;
	rtw_pci_get_tx_data(skb)->sn = info->sn;
	skb_queue_tail(&t->queue, skb);

	d = &t->d[t->wp];
	/* OWN is where USB has another bit */
	desc.w0 = (desc.w0 & ~cpu_to_le32(OWN)) | cpu_to_le32(TXD_FIRST_SEG);
	desc.w7 = cpu_to_le32(skb->len);
	d->d = desc;
	d->addr = cpu_to_le32(dma);
	d->addr_hi = 0;
	wmb();
	WRITE_ONCE(d->d.w0, desc.w0 | cpu_to_le32(OWN));
	if (q != RTW_TX_QUEUE_BCN) {
		t->wp = (t->wp + 1) % t->len;
		set_bit(q, r->queued);
	}
	spin_unlock_bh(&r->lock);
	return (0);
}

static int
rings_tx_write(struct rtw_dev *rtwdev, struct rtw_tx_pkt_info *info, struct sk_buff *skb)
{
	enum rtw_tx_queue_type q = rtw_tx_queue_mapping(skb);
	struct rings *r = RINGS(rtwdev);
	struct tx_ring *t = &r->tx[q];
	int error, ac = skb_get_queue_mapping(skb);	/* (it may be gone when tx_put() is back) */

	if ((error = tx_put(rtwdev, info, skb, q)) != 0)
		return (error);
	spin_lock_bh(&r->lock);
	if (avail_desc(t->wp, t->rp, t->len) < 2) {
		ieee80211_stop_queue(rtwdev->hw, ac);
		t->stopped = true;
	}
	spin_unlock_bh(&r->lock);
	return (0);
}

static void
rings_tx_kick_off(struct rtw_dev *rtwdev)
{
	struct rings *r = RINGS(rtwdev);
	int q;

	for (q = 0; q < QUEUES; q++)
		if (test_and_clear_bit(q, r->queued))
			rtw_write16(rtwdev, RTK_PCI_CTRL, queues[q].kick);
}

/* What the firmware keeps on the card goes there like a beacon. */
static int
rings_write_rsvd_page(struct rtw_dev *rtwdev, u8 *buf, u32 size)
{
	struct rtw_tx_pkt_info info = {0};
	struct sk_buff *skb;
	int error;

	if ((skb = rtw_tx_write_data_rsvd_page_get(rtwdev, &info, buf, size)) == NULL)
		return (-ENOMEM);
	if ((error = tx_put(rtwdev, &info, skb, RTW_TX_QUEUE_BCN)) != 0) {
		dev_kfree_skb_any(skb);
		return (error);
	}
	rtw_write16(rtwdev, RTK_PCI_CTRL, queues[RTW_TX_QUEUE_BCN].kick);
	return (0);
}

/* The firmware of these chips takes commands by registers only. */
static int
rings_write_h2c(struct rtw_dev *rtwdev, u8 *buf, u32 size)
{
	return (-EOPNOTSUPP);
}

/* Frames that are out. The lock is held. */
static void
tx_done(struct rtw_dev *rtwdev, enum rtw_tx_queue_type q)
{
	struct ieee80211_hw *hw = rtwdev->hw;
	struct rings *r = RINGS(rtwdev);
	struct tx_ring *t = &r->tx[q];
	struct ieee80211_tx_info *info;
	struct sk_buff *skb;
	u8 sn;

	while (t->rp != t->wp && !(READ_ONCE(t->d[t->rp].d.w0) & cpu_to_le32(OWN))) {
		if ((skb = tx_take(r, t)) == NULL)
			break;
		t->rp = (t->rp + 1) % t->len;
		if (t->stopped && avail_desc(t->wp, t->rp, t->len) > 4) {
			ieee80211_wake_queue(hw, skb_get_queue_mapping(skb));
			t->stopped = false;
		}
		info = IEEE80211_SKB_CB(skb);
		if (info->flags & IEEE80211_TX_CTL_REQ_TX_STATUS) {
			sn = rtw_pci_get_tx_data(skb)->sn;
			rtw_tx_report_enqueue(rtwdev, skb, sn);
			continue;
		}
		/* whether it was heard is not known: not a reason to call it lost */
		if (info->flags & IEEE80211_TX_CTL_NO_ACK)
			info->flags |= IEEE80211_TX_STAT_NOACK_TRANSMITTED;
		else
			info->flags |= IEEE80211_TX_STAT_ACK;
		ieee80211_tx_info_clear_status(info);
		ieee80211_tx_status_irqsafe(hw, skb);
	}
}

static void
rings_flush_queues(struct rtw_dev *rtwdev, u32 which, bool drop)
{
	struct rings *r = RINGS(rtwdev);
	struct tx_ring *t;
	u32 mask = 0, last;
	int i, q;

	if (which == BIT(rtwdev->hw->queues) - 1)
		mask = BIT(RTW_TX_QUEUE_BCN) - 1 + BIT(RTW_TX_QUEUE_MGMT);
	else
		for (i = 0; i < rtwdev->hw->queues; i++)
			if (which & BIT(i))
				mask |= BIT(rtw_tx_ac_to_hwq(i));
	for (q = 0; q < QUEUES; q++) {
		if (!(mask & BIT(q)))
			continue;
		t = &r->tx[q];
		last = (READ_ONCE(t->wp) + t->len - 1) % t->len;
		for (i = 0; i < 100 && (READ_ONCE(t->d[last].d.w0) & cpu_to_le32(OWN)); i++)
			udelay(10);
	}
}

/* ---- receiving ---- */

static bool
rx_waits(struct rings *r)
{
	return (!(READ_ONCE(r->rxd[r->rx_at].d.w0) & cpu_to_le32(OWN)));
}

static void
rx_one(struct rtw_dev *rtwdev, u32 i)
{
	struct rings *r = RINGS(rtwdev);
	struct ieee80211_rx_status status;
	struct rtw_rx_pkt_stat stat;
	struct rtw_rx_desc desc = r->rxd[i].d;
	struct sk_buff *skb;
	u32 len, before;

	before = le32_get_bits(desc.w0, RTW_RX_DESC_W0_DRV_INFO_SIZE) * 8 + le32_get_bits(desc.w0, RTW_RX_DESC_W0_SHIFT);
	len = le32_get_bits(desc.w0, RTW_RX_DESC_W0_PKT_LEN);
	/* (a message of the firmware has at least its number and a counter) */
	if (len < 2 || before + len > RX_BUF) {
		rtw_dbg(rtwdev, RTW_DBG_RX, "a frame of %u bytes\n", len);
		return;
	}
	/* rtw88 wants the descriptor in front of the frame */
	if ((skb = dev_alloc_skb(sizeof(desc) + before + len)) == NULL)
		return;
	skb_put_data(skb, &desc, sizeof(desc));
	dma_sync_single_for_cpu(rtwdev->dev, *(dma_addr_t *)r->rx[i]->cb, RX_BUF, DMA_FROM_DEVICE);
	skb_put_data(skb, r->rx[i]->data, before + len);
	dma_sync_single_for_device(rtwdev->dev, *(dma_addr_t *)r->rx[i]->cb, RX_BUF, DMA_FROM_DEVICE);

	if (rtw_rx_query_rx_desc(rtwdev, skb->data, &stat, &status) != 0) {
		dev_kfree_skb_any(skb);
		return;
	}
	before += sizeof(desc);
	if (stat.is_c2h) {
		rtw_fw_c2h_cmd_rx_irqsafe(rtwdev, before, skb);
		return;
	}
	skb_pull(skb, before);
	rtw_update_rx_freq_for_invalid(rtwdev, skb, &status, &stat);
	rtw_rx_stats(rtwdev, stat.vif, skb);
	memcpy(skb->cb, &status, sizeof(status));
	ieee80211_rx_napi(rtwdev->hw, NULL, skb, &r->napi);
}

static int
rings_poll(struct napi_struct *napi, int budget)
{
	struct rings *r = container_of(napi, struct rings, napi);
	int done;

	for (done = 0; done < budget && rx_waits(r); done++) {
		rmb();	/* the rest of it is read after OWN */
		rx_one(r->rtwdev, r->rx_at);
		rx_give(r, r->rx_at);
		r->rx_at = (r->rx_at + 1) % RTK_MAX_RX_DESC_NUM;
	}
	if (done < budget) {
		napi_complete_done(napi, done);
		spin_lock_bh(&r->lock);
		if (r->running)
			irq_on(r->rtwdev, true);
		spin_unlock_bh(&r->lock);
		/* what came between the last look and the interrupt */
		if (rx_waits(r))
			napi_schedule(napi);
	}
	return (done);
}

/* ---- interrupts ---- */

static irqreturn_t
rings_irq(int irq, void *arg)
{
	/* off until rings_irq_thread() has looked: a message that is only sent for a new bit would get lost */
	irq_off(arg);
	lx_irq_had(irq, 0);
	return (IRQ_WAKE_THREAD);
}

static irqreturn_t
rings_irq_thread(int irq, void *arg)
{
	struct rtw_dev *rtwdev = arg;
	struct rings *r = RINGS(rtwdev);
	u32 s0, s1;
	bool rx;

	spin_lock_bh(&r->lock);
	s0 = rtw_read32(rtwdev, RTK_PCI_HISR0);
	s1 = rtw_read32(rtwdev, RTK_PCI_HISR1);
	/* a card that is gone, or asleep */
	if (s0 == 0xffffffff)
		s0 = s1 = 0;
	s0 &= IRQ_TX0 | IRQ_RX0;
	s1 &= IRQ_RX1;
	rtw_write32(rtwdev, RTK_PCI_HISR0, s0);
	rtw_write32(rtwdev, RTK_PCI_HISR1, s1);
	lx_irq_had(irq, s0 | s1);

	if (s0 & IMR_MGNTDOK)
		tx_done(rtwdev, RTW_TX_QUEUE_MGMT);
	if (s0 & IMR_HIGHDOK)
		tx_done(rtwdev, RTW_TX_QUEUE_HI0);
	if (s0 & IMR_BEDOK)
		tx_done(rtwdev, RTW_TX_QUEUE_BE);
	if (s0 & IMR_BKDOK)
		tx_done(rtwdev, RTW_TX_QUEUE_BK);
	if (s0 & IMR_VODOK)
		tx_done(rtwdev, RTW_TX_QUEUE_VO);
	if (s0 & IMR_VIDOK)
		tx_done(rtwdev, RTW_TX_QUEUE_VI);
	rx = (s0 & IRQ_RX0) || (s1 & IRQ_RX1);
	if (r->running) {
		if (rx)
			napi_schedule(&r->napi);
		/* (rings_poll() lets those for frames in again) */
		irq_on(rtwdev, !rx);
	}
	spin_unlock_bh(&r->lock);
	return (IRQ_HANDLED);
}

/* ---- the card ---- */

static const struct rtw_hci_ops rings_ops = {
	.tx_write = rings_tx_write,
	.tx_kick_off = rings_tx_kick_off,
	.flush_queues = rings_flush_queues,
	.setup = rings_setup,
	.start = rings_start,
	.stop = rings_stop,
	.deep_ps = rings_deep_ps,
	.link_ps = rings_link_ps,
	.interface_cfg = rings_interface_cfg,
	.write_firmware_page = rtw_write_firmware_page,
	.read8 = rings_read8,
	.read16 = rings_read16,
	.read32 = rings_read32,
	.write8 = rings_write8,
	.write16 = rings_write16,
	.write32 = rings_write32,
	.write_data_rsvd_page = rings_write_rsvd_page,
	.write_data_h2c = rings_write_h2c,
};

/*
 * How the card's memory for frames is divided on this bus, and which queue gets
 * which part ([1] is PCI in rtw88's tables, where these chips have nothing, or
 * the values of a later one).
 */
static const struct rtw_page_table pages[] = { [1] = { .hq_num = 8, .nq_num = 0, .lq_num = 8, .exq_num = 0, .gapq_num = 1 } };
static const struct rtw_rqpn rqpn[] = {
	[1] = {
		.dma_map_vo = RTW_DMA_MAPPING_HIGH, .dma_map_vi = RTW_DMA_MAPPING_NORMAL,
		.dma_map_be = RTW_DMA_MAPPING_LOW, .dma_map_bk = RTW_DMA_MAPPING_LOW,
		.dma_map_mg = RTW_DMA_MAPPING_HIGH, .dma_map_hi = RTW_DMA_MAPPING_HIGH,
	},
};

static void
chip_for_pci(struct rtw_chip_info *c)
{
	c->page_table = pages;
	c->rqpn_table = rqpn;
	/* 256 pages: 245 for frames on the 8723B, 247 on the others */
	c->rsvd_drv_pg_num = c->id == RTW_CHIP_TYPE_8723B ? 11 : 9;
	/* linux-firmware has no file of rtw88 for this one, but that of the PCIe card is of the same kind */
	if (c->id == RTW_CHIP_TYPE_8723B)
		c->fw_name = "rtlwifi/rtl8723befw_36.bin";
}

static void
rings_release(struct rings *r)
{
	rings_free(r);
	if (r->netdev != NULL) {
		netif_napi_del(&r->napi);
		free_netdev(r->netdev);
	}
	if (r->mmap != NULL) {
		pci_iounmap(r->pdev, r->mmap);
		pci_release_regions(r->pdev);
	}
	pci_disable_device(r->pdev);
}

static int
rings_probe(struct pci_dev *pdev, const struct pci_device_id *id)
{
	struct ieee80211_hw *hw;
	struct rtw_dev *rtwdev;
	struct rings *r;
	int error;

	if ((hw = ieee80211_alloc_hw(sizeof(*rtwdev) + sizeof(*r), &rtw_ops)) == NULL)
		return (-ENOMEM);
	rtwdev = hw->priv;
	rtwdev->hw = hw;
	rtwdev->dev = &pdev->dev;
	r = RINGS(rtwdev);
	r->rtwdev = rtwdev;
	r->pdev = pdev;
	r->cold = true;
	spin_lock_init(&r->lock);
	memcpy(&r->chip, (const void *)id->driver_data, sizeof(r->chip));
	chip_for_pci(&r->chip);
	rtwdev->chip = &r->chip;
	rtwdev->hci.ops = &rings_ops;
	rtwdev->hci.type = RTW_HCI_TYPE_PCIE;
	if ((error = rtw_core_init(rtwdev)) != 0)
		goto free_hw;

	if ((error = pci_enable_device(pdev)) != 0)
		goto deinit;
	pci_set_master(pdev);
	pci_set_drvdata(pdev, hw);
	SET_IEEE80211_DEV(hw, &pdev->dev);
	if ((error = pci_request_regions(pdev, "rtw88")) != 0)
		goto release;
	r->mmap_len = pci_resource_len(pdev, 2);
	if ((r->mmap = pci_iomap(pdev, 2, r->mmap_len)) == NULL) {
		pci_release_regions(pdev);
		error = -ENOMEM;
		goto release;
	}
	if ((error = rings_alloc(r)) != 0)
		goto release;
	if ((r->netdev = alloc_netdev_dummy(0)) == NULL) {
		error = -ENOMEM;
		goto release;
	}
	netif_napi_add(r->netdev, &r->napi, rings_poll);

	if ((error = rtw_chip_info_setup(rtwdev)) != 0) {
		rtw_err(rtwdev, "failed to setup chip information\n");
		goto release;
	}
	/* there is no Bluetooth in an 8812A, whatever its board says of one beside it: rtw88 has no tables for that */
	if (r->chip.id == RTW_CHIP_TYPE_8812A)
		rtwdev->efuse.btcoex = false;

	if ((error = rtw_register_hw(rtwdev, hw)) != 0) {
		rtw_err(rtwdev, "failed to register hw\n");
		goto release;
	}
	if ((error = pci_alloc_irq_vectors(pdev, 1, 1, PCI_IRQ_INTX | PCI_IRQ_MSI)) > 0 &&
	    (error = devm_request_threaded_irq(rtwdev->dev, pdev->irq, rings_irq, rings_irq_thread, IRQF_SHARED, "rtw88", rtwdev)) != 0)
		pci_free_irq_vectors(pdev);
	if (error < 0) {
		rtw_err(rtwdev, "no interrupt\n");
		rtw_unregister_hw(rtwdev, hw);
		goto release;
	}
	return (0);

release:
	rings_release(r);
deinit:
	rtw_core_deinit(rtwdev);
free_hw:
	ieee80211_free_hw(hw);
	return (error);
}

static void
rings_remove(struct pci_dev *pdev)
{
	struct ieee80211_hw *hw = pci_get_drvdata(pdev);
	struct rtw_dev *rtwdev;

	if (hw == NULL)
		return;
	rtwdev = hw->priv;
	rtw_unregister_hw(rtwdev, hw);
	irq_off(rtwdev);
	devm_free_irq(rtwdev->dev, pdev->irq, rtwdev);
	pci_free_irq_vectors(pdev);
	rings_release(RINGS(rtwdev));
	rtw_core_deinit(rtwdev);
	ieee80211_free_hw(hw);
}

static const struct pci_device_id rings_ids[] = {
	{ PCI_DEVICE(PCI_VENDOR_ID_REALTEK, 0x8812), .driver_data = (kernel_ulong_t)&rtw8812a_hw_spec },
	{ PCI_DEVICE(PCI_VENDOR_ID_REALTEK, 0x8821), .driver_data = (kernel_ulong_t)&rtw8821a_hw_spec },
	{ PCI_DEVICE(PCI_VENDOR_ID_REALTEK, 0xb723), .driver_data = (kernel_ulong_t)&rtw8723b_hw_spec },
	{}
};
MODULE_DEVICE_TABLE(pci, rings_ids);

static struct pci_driver rtw_rings_driver = {
	.name = "wlan",
	.id_table = rings_ids,
	.probe = rings_probe,
	.remove = rings_remove,
	.driver.pm = &rtw_pm_ops,
	.shutdown = rtw_pci_shutdown,
	.err_handler = &rtw_pci_err_handler,
};
module_pci_driver(rtw_rings_driver);
