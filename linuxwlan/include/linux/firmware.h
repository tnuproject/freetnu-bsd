#ifndef _LINUX_FIRMWARE_H
#define _LINUX_FIRMWARE_H

#include <linux/types.h>
#include <linux/gfp.h>

struct device;
struct firmware { size_t size; const u8 *data; };

int	lx_request_firmware(const struct firmware **, const char *, struct device *, int);
int	lx_request_firmware_later(const char *, struct device *, void *, void (*)(const struct firmware *, void *));
void	release_firmware(const struct firmware *);
#define request_firmware(f, n, d)		lx_request_firmware(f, n, d, 1)
#define firmware_request_nowarn(f, n, d)	lx_request_firmware(f, n, d, 0)
#define request_firmware_direct(f, n, d)	lx_request_firmware(f, n, d, 0)
#define request_firmware_nowait(m, u, n, d, g, c, f) lx_request_firmware_later(n, d, c, f)
#define firmware_request_nowait_nowarn(m, n, d, g, c, f) lx_request_firmware_later(n, d, c, f)

#endif
