/*
 * What if_freetnu.c keeps about each interface, shared with if_wlan.c.
 */
#ifndef _FREETNU_IF_FREETNU_H_
#define _FREETNU_IF_FREETNU_H_

struct freetnu_if {
	TAILQ_ENTRY(freetnu_if)	 fi_list;
	struct ifnet		*fi_ifp;
	uint32_t		 fi_index;	/* in FreeTNU's stack */
	int			 fi_dead;
	struct task		 fi_task;
	struct timeout		 fi_retry;
	int			 fi_tries;

	/* asked by the stack */
	int			 fi_want_up;
	int			 fi_want_promisc;
	u_int			 fi_want_mtu;	/* 0: as it is */
	uint64_t		 fi_want_addr;	/* its bytes as a number, 0: none */
	int			 fi_allmulti;	/* done */

	/* last seen, for the stack to read at any time */
	int			 fi_link;	/* LINK_STATE_* */
	uint64_t		 fi_baudrate;
	uint64_t		 fi_media;	/* active media word, 0 unknown */
	int			 fi_error;	/* of the last attempt to go up */

	int			 fi_modem;	/* umb(4): IP packets, no Ethernet */

	/* wireless (if_wlan.c) */
	int			 fi_wlan;	/* it is a wireless one */
	int			 fi_wlan_changed; /* another network or key */
	int			 fi_scan_asked;
	time_t			 fi_scan_until;	/* radio on until, uptime */
	uint8_t			 fi_ssid[32];
	int			 fi_ssid_len;	/* 0: no network wanted */
	int			 fi_has_psk;
	uint8_t			 fi_psk[32];
	/* WPA3: its password element before the addresses, the password */
	int			 fi_has_pt;
	uint8_t			 fi_pt[64];
	uint8_t			 fi_pass[64];
	int			 fi_pass_len;
	/* 802.1X: no key yet, a program finds it out with the network */
	int			 fi_eap;
	int			 fi_pmk_new;
	uint8_t			 fi_pmk[32];
	uint8_t			 fi_pmk_bssid[6];
};

int	freetnu_wlan_is(struct ifnet *);
int	freetnu_wlan_wanted(struct freetnu_if *);
int	freetnu_wlan_mbps(struct freetnu_if *);
void	freetnu_wlan_configure(struct freetnu_if *);
void	freetnu_wlan_address(struct freetnu_if *, const uint8_t *);

#endif
