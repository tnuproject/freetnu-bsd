/*
 * As much of FreeBSD's miibus as axgbe asks for: one PHY with the registers
 * that IEEE 802.3 gives to all of them. Ours.
 */
#ifndef _FREETNU_MII_H_
#define _FREETNU_MII_H_
#include <sys/queue.h>
#include <sys/bus.h>
#include <net/if_media.h>
#include <dev/mii/mii.h>

struct mii_data;
struct mii_softc {
	LIST_ENTRY(mii_softc) mii_list;
	struct mii_data	*mii_pdata;
};
struct mii_data {
	struct ifmedia	 mii_media;
	uint64_t	 mii_media_active;
	int		 mii_media_status;
	LIST_HEAD(, mii_softc) mii_phys;
	struct mii_softc one;
	device_t	 dev;			/* the card */
	int		 phy, cap, ext;		/* its address, what it can do */
	uint64_t	 told_active;
	int		 told_status;
};

#define BMSR_DEFCAPMASK		0xffffffff
#define MII_OFFSET_ANY		-1
#define MIIF_FORCEANEG		0
#define MII_OUI(a, b)		((a) << 6 | (b) >> 10)
#define MII_MODEL(b)		(((b) & 0x03f0) >> 4)
#ifndef ENOLINK
#define ENOLINK			ENOTCONN
#endif

/* (iflib asks the driver itself: what it gives for that is not called) */
int	mii_attach(device_t, device_t *, if_t, void *, void *, int, int, int, int);
void	mii_tick(struct mii_data *);
void	mii_pollstat(struct mii_data *);
int	mii_mediachg(struct mii_data *);
void	PHY_RESET(struct mii_softc *);
#endif
