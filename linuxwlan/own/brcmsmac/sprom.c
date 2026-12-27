/*
 * Copyright (c) 2010 Broadcom Corporation
 *
 * Permission to use, copy, modify, and/or distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 *
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
 * WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR ANY
 * SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
 * WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN ACTION
 * OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF OR IN
 * CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 */
/*
 * The memory of Broadcom's wireless cards: an SPROM beside the chip, or the
 * fuses (OTP) inside it. After srom.c and otp.c, which brcmsmac had of its
 * own in Linux 3.2. Cards with these chips have layout 8 or 9.
 */
#include "../../include/lx.h"
#include <linux/pci.h>
#include <chipcommon.h>
#include "bus.h"

#define WORDS			220	/* the last one: checksum and revision */
#define MEMORY			0x800	/* of ChipCommon: the SPROM, or the fuses */
#define SROMCTL_PRESENT		0x1
#define OTPP_BUSY		0x80000000
#define OTPP_INIT		0x04000000
#define OTPS_HW			0x00000100	/* the fuses hold what an SPROM would */
#define OTP_BASE		20	/* words: the general use region */
#define OTP_PROGRAMMED		3	/* in it: which parts are filled (bits 12 to 15) */
#define OTP_SROM		4	/* in it: like an SPROM from here on */

/* CRC-8, polynomial x^8+x^7+x^6+x^4+x^2+1, lowest bit first; over all of it, checksum included, 0x9f comes out. */
static int
good(const u16 *w)
{
	u8 crc = 0xff, rev = w[WORDS - 1] & 0xff;
	int i, k;

	if (w[0] == 0xffff)
		return (0);	/* empty */
	for (i = 0; i < WORDS * 2; i++) {
		crc ^= i & 1 ? w[i / 2] >> 8 : w[i / 2] & 0xff;
		for (k = 0; k < 8; k++)
			crc = crc & 1 ? crc >> 1 ^ 0xab : crc >> 1;
	}
	return (crc == 0x9f && (rev == 8 || rev == 9));
}

static int
take(struct bcma_device *cc, u32 first, u16 *w)
{
	int i;

	for (i = 0; i < WORDS; i++)
		w[i] = bcma_read16(cc, MEMORY + (first + i) * 2);
	return (good(w));
}

/* From the fuses. */
static int
fuses(struct bcma_bus *b, u16 *w)
{
	struct bcma_device *cc = b->drv_cc.core;
	u32 st, size = (bcma_read32(cc, CC(capabilities)) & CC_CAP_OTPSIZE) >> CC_CAP_OTPSIZE_SHIFT;
	u32 words = size == 1 ? 128 : size == 2 ? 256 : size == 5 ? 384 : 0;
	u32 at = OTP_BASE + OTP_SROM;
	int i;

	if (b->chipinfo.id == BCMA_CHIP_ID_BCM4313 && (bcma_read32(cc, CC(chipstatus)) & 2) == 0)
		return (0);	/* they are switched off */
	if (words < at + WORDS)
		return (0);
	bcma_write32(cc, CC(otpprog), OTPP_BUSY | OTPP_INIT);
	for (i = 0; (bcma_read32(cc, CC(otpprog)) & OTPP_BUSY) && i < 10000; i++)
		udelay(10);
	st = bcma_read32(cc, CC(otpstatus));
	if (b->chipinfo.id != BCMA_CHIP_ID_BCM4313)
		st |= (u32)(bcma_read16(cc, MEMORY + (OTP_BASE + OTP_PROGRAMMED) * 2) >> 12) << 8;
	if ((st & OTPS_HW) == 0)
		return (0);
	if (take(cc, at, w))
		return (1);
	/* where the chip itself says that they begin */
	at = (bcma_read32(cc, CC(otplayout)) & 0xfff) / 16;
	return (at + WORDS <= words && take(cc, at, w));
}

/* A field of a word. */
#define F(at, mask)	((w[at] & (mask)) >> __builtin_ctz(mask))
#define LONG(at)	((u32)w[(at) + 1] << 16 | w[at])

static void
mac(u8 *a, const u16 *w)
{
	int i;

	for (i = 0; i < 6; i++)
		a[i] = i & 1 ? w[i / 2] & 0xff : w[i / 2] >> 8;
}

static void
understand(struct ssb_sprom *s, const u16 *w)
{
	const u16 *p;
	int i, k;

	s->revision = w[WORDS - 1] & 0xff;
	s->board_rev = w[65];
	s->boardflags_lo = w[66];
	s->boardflags_hi = w[67];
	s->boardflags2_lo = w[68];
	s->boardflags2_hi = w[69];
	mac(s->il0mac, w + 70);
	s->alpha2[0] = w[73] >> 8;
	s->alpha2[1] = w[73] & 0xff;
	s->ant_available_bg = F(78, 0x00ff);
	s->ant_available_a = F(78, 0xff00);
	s->antenna_gain.a0 = F(79, 0x00ff);
	s->antenna_gain.a1 = F(79, 0xff00);
	s->antenna_gain.a2 = F(80, 0x00ff);
	s->antenna_gain.a3 = F(80, 0xff00);
	/* (all ones: nobody wrote it) */
	s->txchain = F(81, 0x000f) == 0xf ? 0 : F(81, 0x000f);
	s->rxchain = F(81, 0x00f0) == 0xf ? 0 : F(81, 0x00f0);
	s->antswitch = F(81, 0xff00) == 0xff ? 0 : F(81, 0xff00);
	s->rssisav2g = F(82, 0x0700);
	s->rssismc2g = F(82, 0x00f0);
	s->rssismf2g = F(82, 0x000f);
	s->rxpo2g = F(86, 0x00ff);
	s->fem.ghz2.tssipos = F(87, 0x0001);
	s->fem.ghz2.extpa_gain = F(87, 0x0006);
	s->fem.ghz2.pdet_range = F(87, 0x00f8);
	s->fem.ghz2.tr_iso = F(87, 0x0700);
	s->fem.ghz2.antswlut = F(87, 0xf800);
	s->fem.ghz5.tssipos = F(88, 0x0001);
	s->fem.ghz5.extpa_gain = F(88, 0x0006);
	s->fem.ghz5.pdet_range = F(88, 0x00f8);
	s->fem.ghz5.tr_iso = F(88, 0x0700);
	s->fem.ghz5.antswlut = F(88, 0xf800);
	s->tempthresh = F(89, 0xff00);
	s->tempoffset = F(89, 0x00ff);
	s->rawtempsense = F(90, 0x01ff);
	s->measpower = F(90, 0xfe00);
	s->tempsense_slope = F(91, 0x00ff);
	s->tempsense_option = F(91, 0x0300);
	s->tempcorrx = F(91, 0xfc00);
	s->freqoffset_corr = F(92, 0x000f);
	s->iqcal_swp_dis = F(92, 0x0010);
	s->hw_iqcal_en = F(92, 0x0020);
	s->phycal_tempdelta = F(93, 0x00ff);

	/* 16 words for each transmitter; the first are also those of a card with one (4313) */
	for (i = 0, p = w + 96; i < ARRAY_SIZE(s->core_pwr_info); i++, p += 16) {
		s->core_pwr_info[i].itssi_2g = p[0] >> 8;
		s->core_pwr_info[i].maxpwr_2g = p[0] & 0xff;
		s->core_pwr_info[i].itssi_5g = p[4] >> 8;
		s->core_pwr_info[i].maxpwr_5g = p[4] & 0xff;
		s->core_pwr_info[i].maxpwr_5gl = p[5] >> 8;
		s->core_pwr_info[i].maxpwr_5gh = p[5] & 0xff;
		for (k = 0; k < 3; k++) {
			s->core_pwr_info[i].pa_2g[k] = p[1 + k];
			s->core_pwr_info[i].pa_5g[k] = p[6 + k];
			s->core_pwr_info[i].pa_5gl[k] = p[9 + k];
			s->core_pwr_info[i].pa_5gh[k] = p[12 + k];
		}
	}
	s->pa0b0 = w[97];
	s->pa0b1 = w[98];
	s->pa0b2 = w[99];

	/* how much weaker each rate goes out; layout 9 has other rates in this place, for which brcmsmac does not ask */
	s->cck2gpo = w[160];
	s->ofdm2gpo = LONG(161);
	s->ofdm5gpo = LONG(163);
	s->ofdm5glpo = LONG(165);
	s->ofdm5ghpo = LONG(167);
	for (i = 0; i < 8; i++) {
		s->mcs2gpo[i] = w[169 + i];
		s->mcs5gpo[i] = w[177 + i];
		s->mcs5glpo[i] = w[185 + i];
		s->mcs5ghpo[i] = w[193 + i];
	}
	s->cddpo = w[201];
	s->stbcpo = w[202];
	s->bw40po = w[203];
	s->bwduppo = w[204];
}

int
bcma_sprom_get(struct bcma_bus *b)
{
	struct bcma_device *cc = b->drv_cc.core;
	int e = 0, beside;
	u16 *w;

	if ((w = kzalloc(WORDS * sizeof(*w), GFP_KERNEL)) == NULL)
		return (-ENOMEM);
	if (cc->id.rev >= 31)
		beside = (bcma_read32(cc, CC(capabilities)) & CC_CAP_SROM) && (bcma_read32(cc, CC(sromcontrol)) & SROMCTL_PRESENT);
	else
		beside = b->chipinfo.id != BCMA_CHIP_ID_BCM4313 || (bcma_read32(cc, CC(chipstatus)) & 1);
	if (beside ? take(cc, 0, w) : fuses(b, w))
		understand(&b->sprom, w);
	else {
		dev_err(&cc->dev, "its %s cannot be read: %04x %04x, layout %u\n", beside ? "SPROM" : "fuses", w[0], w[1], w[WORDS - 1] & 0xff);
		e = -EIO;
	}
	kfree(w);
	return (e);
}
