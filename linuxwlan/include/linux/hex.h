#ifndef _LX_LINUX_HEX_H
#define _LX_LINUX_HEX_H
#include <linux/types.h>
static inline int hex_to_bin(unsigned char c) { return (c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1); }
static inline int hex2bin(u8 *d, const char *s, size_t n) { for (; n > 0; n--, s += 2) { int h = hex_to_bin(s[0]), l = hex_to_bin(s[1]); if (h < 0 || l < 0) return (-EINVAL); *d++ = h << 4 | l; } return (0); }
#endif
