/* FreeTNU: what Linux has in this header and the drivers in fromlinux/ use. BSD 2-Clause license, see LICENSE. */
#ifndef _FT_LINUX_ARGS_H
#define _FT_LINUX_ARGS_H
#define FT_NTH(a1, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12, a13, a14, a15, a16, n, ...) n
/* how many arguments there are, 0 to 15 */
#define COUNT_ARGS(...) FT_NTH(0, ##__VA_ARGS__, 15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 0)
#define FT_CONCAT(a, b) a ## b
#define CONCATENATE(a, b) FT_CONCAT(a, b)
#endif
