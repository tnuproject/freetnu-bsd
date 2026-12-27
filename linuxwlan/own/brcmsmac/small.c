/* Small things brcmsmac wants: its messages, no debugfs, sine and cosine. */
#include "../../include/lx.h"
#include <linux/cordic.h>
#include <linux/bcma/bcma.h>
#include "debug.h"

static void
say(int level, struct device *d, const char *f, va_list ap)
{
	static const char *last;
	static int when;
	char s[256];

	/* (a card that is gone says so at each tick) */
	if (f == last && ticks - when < hz)
		return;
	last = f;
	when = ticks;
	lx_vsnprintf(s, sizeof(s), f, ap);
	lx_dev_printk(level, d, "%s", s);
}
#define SAY(name, level) \
void name(struct device *d, const char *f, ...) { va_list ap; va_start(ap, f); say(level, d, f, ap); va_end(ap); }
SAY(__brcms_info, 6)
SAY(__brcms_warn, 4)
SAY(__brcms_crit, 2)

/* What comes with each scan and is no error: that a network was joined, and what the driver need not do about it. */
static int
chat(const char *f)
{
	static const char *const ends[] = { "(implement)\n", "%sassociated\n" };
	size_t n = strlen(f), k;
	int i;

	for (i = 0; i < ARRAY_SIZE(ends); i++)
		if ((k = strlen(ends[i])) <= n && strcmp(f + n - k, ends[i]) == 0)
			return (1);
	return (0);
}

void
__brcms_err(struct device *d, const char *f, ...)
{
	va_list ap;

	if (chat(f))
		return;
	va_start(ap, f);
	say(3, d, f, ap);
	va_end(ap);
}

void brcms_debugfs_init(void) { }
void brcms_debugfs_exit(void) { }
void brcms_debugfs_attach(struct brcms_pub *p) { }
void brcms_debugfs_detach(struct brcms_pub *p) { }
void brcms_debugfs_create_files(struct brcms_pub *p) { }

/* 65536 times the sine of 0 to 90 degrees */
static const u32 sines[91] = {
	0, 1144, 2287, 3430, 4572, 5712, 6850, 7987, 9121, 10252, 11380, 12505, 13626,
	14742, 15855, 16962, 18064, 19161, 20252, 21336, 22415, 23486, 24550, 25607, 26656, 27697,
	28729, 29753, 30767, 31772, 32768, 33754, 34729, 35693, 36647, 37590, 38521, 39441, 40348,
	41243, 42126, 42995, 43852, 44695, 45525, 46341, 47143, 47930, 48703, 49461, 50203, 50931,
	51643, 52339, 53020, 53684, 54332, 54963, 55578, 56175, 56756, 57319, 57865, 58393, 58903,
	59396, 59870, 60326, 60764, 61183, 61584, 61966, 62328, 62672, 62997, 63303, 63589, 63856,
	64104, 64332, 64540, 64729, 64898, 65048, 65177, 65287, 65376, 65446, 65496, 65526, 65536,
};

static s32
sine(u32 d)
{
	d %= 360;
	return (d <= 90 ? (s32)sines[d] : d <= 180 ? (s32)sines[180 - d] : d <= 270 ? -(s32)sines[d - 180] : -(s32)sines[360 - d]);
}

struct cordic_iq
cordic_calc_iq(s32 degrees)
{
	u32 d = (degrees % 360 + 360) % 360;

	return ((struct cordic_iq){ .i = sine(d + 90), .q = sine(d) });
}
