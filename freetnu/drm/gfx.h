/*
 * The C glue of the graphics drivers (drm.kmod) and the Rust side it stands
 * on, kernel/src/compat/gfx.rs. The two must agree.
 */
#ifndef _FREETNU_GFX_H_
#define _FREETNU_GFX_H_

#include <sys/types.h>

/* ---- a page fault in a program's mapping of an object ---- */
struct freetnu_fault {
	uint64_t	start, end;	/* the mapping as it was made ... */
	uint64_t	offset;		/* ... and its offset in the object */
	uint64_t	addr;		/* the page that is missing */
	uint64_t	lo, hi;		/* what is left of the mapping */
	int		prot;
	int		write;
	int		wc;
};

/* ---- what this image does for the kernel ---- */
struct file;
struct uvm_object;
/*
 * vt(): the program that had the screen gets it back; the text console is
 * shown while the program keeps running; the program gave the screen up
 */
#define GFX_VT_BACK	0
#define GFX_VT_AWAY	1
#define GFX_VT_TEXT	2

struct freetnu_gfx_ops {
	int	(*open)(int unit, int flags, int *minor);
	void	(*close)(int minor);
	int	(*ioctl)(int minor, u_long cmd, caddr_t data);
	int	(*read)(int minor, void *, size_t, size_t *done);
	int	(*poll)(int minor);
	void	*(*mmap)(int minor, int prot, uint64_t off, uint64_t len);
	int	(*fault)(void *uobj, const void *space,
		    const struct freetnu_fault *);
	void	(*uobj_rele)(void *uobj);
	void	(*file_rele)(void *fp);
	int	(*file_poll)(void *fp);
	int	(*file_ioctl)(void *fp, u_long cmd, caddr_t data);
	int64_t	(*file_size)(void *fp);
	void	*(*file_mmap)(void *fp, int prot, uint64_t *off, uint64_t len);
	const char *(*file_label)(void *fp);
	void	(*vt)(int what);
	int	(*master)(int minor);
	const void *(*events)(int minor);	/* what freetnu_gfx_tell gets */
};

/* ---- what the kernel does for this image ---- */
void	freetnu_gfx_register(struct freetnu_gfx_ops *);
void	freetnu_gfx_card_up(int bus, int dev, int func, const char *driver,
	    int render);
struct freetnu_connector {
	const char	*name;
	int		connected, enabled;
	const uint8_t	*edid;
	size_t		edid_len;
	const char	*modes;
};
void	freetnu_gfx_connectors(const struct freetnu_connector *, size_t);
void	freetnu_gfx_framebuffer(uint64_t va, int w, int h, int stride,
	    int depth);
/*
 * After that, for a display that has to be told what changed: `flush' gets
 * the lines that were drawn on (first, after the last) and says whether to
 * ask again later (not 0).
 */
void	freetnu_gfx_flusher(int (*flush)(int y0, int y1));
/*
 * The program that makes the request, as a number no other program gets; 0 in
 * a thread of the kernel. Pages of a buffer count for the program that made
 * it, wherever they are mapped: charge() is told how many came or went, and
 * answers 0 when it is too much for one program.
 */
uint64_t freetnu_gfx_program(void);
int	freetnu_gfx_charge(uint64_t program, int64_t pages);
/* kernel/src/drivers/virtio/gpu.rs lets go of the device */
void	freetnu_gfx_virtio(int bus, int dev, int func);
void	freetnu_gpu_bound(int bus, int dev, int func, const char *driver);
void	freetnu_gpu_unbound(int bus, int dev, int func);

/* caching of a mapping */
#define FREETNU_WB	0
#define FREETNU_WC	1
#define FREETNU_UC	2
int	freetnu_gfx_user_enter(const void *space, uint64_t va, uint64_t pa,
	    int prot, int cache);
/* take these pages out of all programs */
void	freetnu_gfx_user_revoke(const uint64_t *pa, size_t n);
/* the program that runs, for a driver's thread to write to later */
void	*freetnu_gfx_space_get(void);
void	freetnu_gfx_space_put(void *space);
int	freetnu_gfx_space_write(void *space, uint64_t va, const void *, size_t);
int	freetnu_gfx_in_program(void);
uint64_t freetnu_gfx_user_map(void *uobj, uint64_t off, uint64_t len,
	    int prot, int wc);
void	freetnu_gfx_page_free(uint64_t pa);

/*
 * The program that makes the request, as a number no other program gets; 0 in
 * a thread of the kernel. Pages of a buffer count for the program that made
 * it, wherever they are mapped: charge() is told how many came or went, and
 * answers 0 when it is too much for one program.
 */
uint64_t freetnu_gfx_program(void);
int	freetnu_gfx_charge(uint64_t program, int64_t pages);
void	freetnu_gfx_breathe(void);	/* whoever waits for the kernel goes first */
void	freetnu_drm_breathe(void);	/* the same, asked where it is allowed */
/* may it (a capability by Linux's number)? The kernel's own threads may. */
int	freetnu_gfx_capable(int cap);
void	freetnu_gfx_memory(size_t *total, size_t *free);
void	freetnu_gfx_page_fill(void (*)(uint64_t va));

void	freetnu_gfx_fpu_enter(void);
void	freetnu_gfx_fpu_exit(void);
void	freetnu_gfx_flush_caches(void);

int	freetnu_gfx_fd_reserve(void);
void	freetnu_gfx_fd_set(int fd, void *fp, int cloexec);
void	freetnu_gfx_fd_unset(int fd);
void	*freetnu_gfx_fd_get(int fd);
/* something came for who waits for this open file (see `events' below) */
void	freetnu_gfx_tell(const void *);

const uint8_t *freetnu_gfx_acpi_table(int n);
int	freetnu_backlight_get(int *max, int *cur);
int	freetnu_backlight_set(int value);

/* ---- between the files of this directory ---- */
void	freetnu_uvm_drm_init(void);
void	freetnu_acpi_drm_init(void);
int	freetnu_uvm_fault(void *, const void *, const struct freetnu_fault *);
int	freetnu_file_poll(void *);
int	freetnu_file_ioctl(void *, u_long, caddr_t);
int64_t	freetnu_file_size(void *);
void	*freetnu_file_mmap(void *, int, uint64_t *, uint64_t);
const char *freetnu_file_label(void *);
void	freetnu_file_rele(void *);

/* ---- for TTM ---- */
struct uvm_object;
void	freetnu_uao_charge_to(struct uvm_object *, uint64_t program);

/* ---- for the driver images ---- */
struct cfattach;
struct cfdriver;
/* make a driver known to autoconf and offer it the display controllers */
int	freetnu_gfx_attach(const struct cfattach *, struct cfdriver *,
	    const char *name);

#endif /* _FREETNU_GFX_H_ */
