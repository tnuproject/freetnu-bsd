/* See freetnu_mii.h. */
#include <sys/param.h>
#include <sys/malloc.h>
#include <net/if.h>
#include <net/if_var.h>
#include "freetnu_mii.h"

static int
get(struct mii_data *m, int reg)
{
	int (*f)(device_t, int, int) = fb_method(m->dev, "miibus_readreg");

	return (f != NULL ? (*f)(m->dev, m->phy, reg) : 0xffff);
}

static void
put(struct mii_data *m, int reg, int v)
{
	int (*f)(device_t, int, int, int) = fb_method(m->dev, "miibus_writereg");

	if (f != NULL)
		(void)(*f)(m->dev, m->phy, reg, v);
}

/* What the two ends have agreed on. */
void
mii_pollstat(struct mii_data *m)
{
	int st, both, g;

	m->mii_media_status = IFM_AVALID;
	m->mii_media_active = IFM_ETHER;
	/* (that it was lost is kept until it is read) */
	(void)get(m, MII_BMSR);
	st = get(m, MII_BMSR);
	if (st == 0xffff || (st & BMSR_LINK) == 0) {
		m->mii_media_active |= IFM_NONE;
		return;
	}
	if ((st & BMSR_ACOMP) == 0) {
		st = get(m, MII_BMCR);
		if (st & BMCR_AUTOEN) {
			m->mii_media_active |= IFM_NONE;
			return;
		}
		m->mii_media_active |= (st & BMCR_S1000) ? IFM_1000_T : (st & BMCR_S100) ? IFM_100_TX : IFM_10_T;
		m->mii_media_active |= (st & BMCR_FDX) ? IFM_FDX : IFM_HDX;
		m->mii_media_status |= IFM_ACTIVE;
		return;
	}
	m->mii_media_status |= IFM_ACTIVE;
	g = m->ext & (EXTSR_1000TFDX | EXTSR_1000THDX) ? get(m, MII_100T2CR) << 2 & get(m, MII_100T2SR) : 0;
	both = get(m, MII_ANAR) & get(m, MII_ANLPAR);
	if (g & GTSR_LP_1000TFDX)
		m->mii_media_active |= IFM_1000_T | IFM_FDX;
	else if (g & GTSR_LP_1000THDX)
		m->mii_media_active |= IFM_1000_T | IFM_HDX;
	else if (both & ANLPAR_TX_FD)
		m->mii_media_active |= IFM_100_TX | IFM_FDX;
	else if (both & ANLPAR_TX)
		m->mii_media_active |= IFM_100_TX | IFM_HDX;
	else if (both & ANLPAR_10_FD)
		m->mii_media_active |= IFM_10_T | IFM_FDX;
	else if (both & ANLPAR_10)
		m->mii_media_active |= IFM_10_T | IFM_HDX;
	else	/* (more than these registers can say: 2.5 gigabits and up) */
		m->mii_media_active |= IFM_1000_T | IFM_FDX;
}

void
mii_tick(struct mii_data *m)
{
	void (*f)(device_t) = fb_method(m->dev, "miibus_statchg");

	mii_pollstat(m);
	if (m->mii_media_status == m->told_status && m->mii_media_active == m->told_active)
		return;
	m->told_status = m->mii_media_status;
	m->told_active = m->mii_media_active;
	if (f != NULL)
		(*f)(m->dev);
}

void
PHY_RESET(struct mii_softc *s)
{
	struct mii_data *m = s->mii_pdata;
	int i;

	put(m, MII_BMCR, BMCR_RESET);
	for (i = 0; i < 500 && (get(m, MII_BMCR) & BMCR_RESET); i++)
		DELAY(1000);
}

/* Everything that it can do is offered to the other end. */
int
mii_mediachg(struct mii_data *m)
{
	put(m, MII_ANAR, BMSR_MEDIA_TO_ANAR(m->cap) | ANAR_CSMA | ANAR_FC);
	if (m->ext & (EXTSR_1000TFDX | EXTSR_1000THDX))
		put(m, MII_100T2CR, (m->ext & EXTSR_1000TFDX ? GTCR_ADV_1000TFDX : 0) | (m->ext & EXTSR_1000THDX ? GTCR_ADV_1000THDX : 0));
	put(m, MII_BMCR, BMCR_AUTOEN | BMCR_STARTNEG);
	return (0);
}

int
mii_attach(device_t dev, device_t *bus, if_t ifp, void *change, void *status, int caps, int phy, int off, int flags)
{
	struct mii_data t, *m;

	memset(&t, 0, sizeof(t));
	t.dev = dev;
	t.phy = phy;
	t.cap = get(&t, MII_BMSR);
	if (t.cap == 0 || t.cap == 0xffff)
		return (ENXIO);
	if (t.cap & BMSR_EXTSTAT)
		t.ext = get(&t, MII_EXTSR);
	if (*bus != NULL)
		device_delete_child(dev, *bus);
	*bus = device_add_child(dev, "miibus", 0);
	m = malloc(sizeof(*m), M_DEVBUF, M_WAITOK | M_ZERO);
	*m = t;
	LIST_INIT(&m->mii_phys);
	m->one.mii_pdata = m;
	LIST_INSERT_HEAD(&m->mii_phys, &m->one, mii_list);
	(*bus)->softc = m;
	(*bus)->freesoftc = 1;
	device_printf(dev, "PHY %d: %04x %04x\n", phy, get(m, MII_PHYIDR1), get(m, MII_PHYIDR2));
	return (mii_mediachg(m));
}

/* There are no sysctls here: what xgbe-sysctl.c sets before it offers them. */
#include "xgbe.h"
#include "xgbe-common.h"

void
axgbe_sysctl_init(struct xgbe_prv_data *pdata)
{
	pdata->sysctl_xpcs_mmd = 1;
	pdata->link_workaround = 1;
	pdata->tx_pause = 1;
	pdata->rx_pause = 1;
	pdata->enable_rss = 1;
}

void
axgbe_sysctl_exit(struct xgbe_prv_data *pdata)
{
}
