/* SPDX-License-Identifier: ISC */
/*
 * The initial values of the RTL8192E, out of the header of OpenBSD's rtwn(4)
 * (dev/ic/r92creg.h, whose notice stands there). They are for the card on USB
 * and on PCIe.
 */
#ifndef nitems
#define nitems(a) (sizeof(a) / sizeof((a)[0]))
#endif
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-const-variable"
#pragma GCC diagnostic ignored "-Wunused-variable"
#include "../../../dev/ic/r92creg.h"
#pragma GCC diagnostic pop
