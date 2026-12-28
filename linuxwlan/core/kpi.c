/*
 * Small things Linux's wireless drivers call: messages, memory that goes
 * with a device, firmware files, time.
 */
#include "../include/lx.h"
#include <sys/proc.h>
#include <linux/firmware.h>
#include <linux/crc32.h>
#include <linux/sort.h>
#include <linux/dmi.h>
#include <freetnu.h>
#include "core.h"

int lx_debug;		/* boot option wlandebug: what they say for developers too */

/* ---- messages ---- */

struct out { char *p; size_t n, at; };
static void
put(struct out *o, char c)
{
	if (o->at + 1 < o->n)
		o->p[o->at] = c;
	o->at++;
}
static void
put_text(struct out *o, const char *s, int len, int width, int left)
{
	int i;

	for (i = len; !left && i < width; i++)
		put(o, ' ');
	for (i = 0; i < len; i++)
		put(o, s[i]);
	for (i = len; left && i < width; i++)
		put(o, ' ');
}

static void
put_number(struct out *o, uint64_t v, int neg, unsigned int base, int upper, const char *sign, int prec, int width, int zero, int left, int alt)
{
	const char *dig = upper ? "0123456789ABCDEF" : "0123456789abcdef";
	char b[72];
	int i = sizeof(b), n;

	do
		b[--i] = dig[v % base];
	while ((v /= base) != 0);
	n = sizeof(b) - i;
	for (; n < prec && i > 8; n++)
		b[--i] = '0';
	if (zero && !left && prec < 0) {
		int extra = (neg || *sign ? 1 : 0) + (alt && base == 16 ? 2 : 0);

		for (; n + extra < width && i > 8; n++)
			b[--i] = '0';
	}
	if (alt && base == 16) {
		b[--i] = upper ? 'X' : 'x';
		b[--i] = '0';
	} else if (alt && base == 8)
		b[--i] = '0';
	if (neg)
		b[--i] = '-';
	else if (*sign)
		b[--i] = *sign;
	put_text(o, b + i, sizeof(b) - i, width, left);
}

static void
put_hex(struct out *o, const uint8_t *p, int n, char sep)
{
	static const char dig[] = "0123456789abcdef";
	int i;

	for (i = 0; i < n; i++) {
		if (i > 0 && sep != 0)
			put(o, sep);
		put(o, dig[p[i] >> 4]);
		put(o, dig[p[i] & 15]);
	}
}

int
lx_vsnprintf(char *buf, size_t size, const char *f, va_list ap)
{
	struct out o = { buf, size, 0 };

	for (; *f != '\0'; f++) {
		int left = 0, zero = 0, alt = 0, width = -1, prec = -1, len = 0, neg = 0;
		const char *sign = "", *s;
		uint64_t v;
		char c;

		if (*f != '%') {
			put(&o, *f);
			continue;
		}
		for (f++;; f++) {
			if (*f == '-') left = 1;
			else if (*f == '0') zero = 1;
			else if (*f == '#') alt = 1;
			else if (*f == '+') sign = "+";
			else if (*f == ' ') sign = " ";
			else break;
		}
		if (*f == '*') {
			width = va_arg(ap, int);
			if (width < 0) { left = 1; width = -width; }
			f++;
		} else
			for (; *f >= '0' && *f <= '9'; f++)
				width = (width < 0 ? 0 : width) * 10 + *f - '0';
		if (*f == '.') {
			prec = 0;
			if (*++f == '*') { prec = va_arg(ap, int); f++; }
			else for (; *f >= '0' && *f <= '9'; f++)
				prec = prec * 10 + *f - '0';
		}
		for (;; f++) {
			if (*f == 'l' || *f == 'z' || *f == 't' || *f == 'j' || *f == 'L' || *f == 'q') len += *f == 'l' ? 1 : 2;
			else if (*f == 'h') len--;
			else break;
		}
		switch (c = *f) {
		case '\0':
			f--;
			break;
		case '%':
			put(&o, '%');
			break;
		case 'c': {
			char ch = va_arg(ap, int);

			put_text(&o, &ch, 1, width, left);
			break;
		}
		case 's':
			s = va_arg(ap, const char *);
			if (s == NULL)
				s = "(null)";
			for (len = 0; (prec < 0 || len < prec) && s[len] != '\0'; len++)
				;
			put_text(&o, s, len, width, left);
			break;
		case 'd': case 'i': {
			int64_t d = len > 0 ? va_arg(ap, long) : va_arg(ap, int);

			if (len == -1) d = (short)d;
			if (len == -2) d = (signed char)d;
			neg = d < 0;
			put_number(&o, neg ? -(uint64_t)d : d, neg, 10, 0, sign, prec, width, zero, left, 0);
			break;
		}
		case 'u': case 'x': case 'X': case 'o':
			v = len > 0 ? va_arg(ap, unsigned long) : va_arg(ap, unsigned int);
			if (len == -1) v = (uint16_t)v;
			if (len == -2) v = (uint8_t)v;
			put_number(&o, v, 0, c == 'u' ? 10 : c == 'o' ? 8 : 16, c == 'X', "", prec, width, zero, left, alt);
			break;
		case 'p': {
			const void *p = va_arg(ap, const void *);
			const uint8_t *b = p;

			switch (f[1]) {
			case 'M': case 'm':
				put_hex(&o, b, 6, f[1] == 'M' ? (f[2] == 'F' ? '-' : ':') : 0);
				f += f[1] == 'M' && f[2] == 'F' ? 2 : 1;
				break;
			case 'V': {
				const struct va_format *vf = p;
				va_list aq;

				va_copy(aq, *vf->va);
				o.at += lx_vsnprintf(o.at < o.n ? o.p + o.at : NULL, o.at < o.n ? o.n - o.at : 0, vf->fmt, aq);
				va_end(aq);
				f++;
				break;
			}
			case 'h': {
				char sep = f[2] == 'C' ? ':' : f[2] == 'D' ? '-' : f[2] == 'N' ? 0 : ' ';

				if (b != NULL)
					put_hex(&o, b, min(max(width, 1), 64), sep);
				f += f[2] == 'C' || f[2] == 'D' || f[2] == 'N' ? 2 : 1;
				break;
			}
			case 'I': case 'i':
				if (f[2] == '4') {
					int i;

					for (i = 0; i < 4; i++) {
						if (i > 0) put(&o, '.');
						put_number(&o, b[i], 0, 10, 0, "", -1, -1, 0, 0, 0);
					}
					f += 2;
					break;
				}
				/* FALLTHROUGH */
			default:
				if (f[1] == 's' || f[1] == 'S' || f[1] == 'f' || f[1] == 'e' || f[1] == 'K' || f[1] == 'x')
					f++;
				put_number(&o, (unsigned long)p, 0, 16, 0, "", -1, width, zero, left, 1);
			}
			break;
		}
		default:
			put(&o, '%');
			put(&o, c);
		}
	}
	if (size > 0)
		buf[min(o.at, size - 1)] = '\0';
	return (o.at);
}

int
lx_snprintf(char *b, size_t n, const char *f, ...)
{
	va_list ap;
	int r;

	va_start(ap, f);
	r = lx_vsnprintf(b, n, f, ap);
	va_end(ap);
	return (r);
}

int
lx_scnprintf(char *b, size_t n, const char *f, ...)
{
	va_list ap;
	int r;

	va_start(ap, f);
	r = lx_vsnprintf(b, n, f, ap);
	va_end(ap);
	return (n == 0 ? 0 : min(r, (int)n - 1));
}

static void
say(int level, const char *who, const char *f, va_list ap)
{
	char s[256], *b = s;
	size_t n;

	if (level >= 7 && !lx_debug)
		return;
	n = min(lx_vsnprintf(s, sizeof(s), f, ap), (int)sizeof(s) - 1);
	/* the level can come as an argument: printk("%s...", KERN_ERR) */
	if (n >= 2 && s[0] == '\001') {
		if (s[1] == '7' && !lx_debug)
			return;
		b += 2;
		n -= 2;
	}
	while (n > 0 && b[n - 1] == '\n')
		b[--n] = '\0';
	if (n > 0)
		printf("%s: %s\n", who, b);
}

void
lx_printk(const char *f, ...)
{
	va_list ap;
	int level = 6;

	if (f[0] == '\001') {
		level = f[1] >= '0' && f[1] <= '7' ? f[1] - '0' : 7;
		f += 2;
	}
	va_start(ap, f);
	say(level, "wlan", f, ap);
	va_end(ap);
}

void
lx_dev_printk(int level, const struct device *d, const char *f, ...)
{
	va_list ap;

	va_start(ap, f);
	say(level, d != NULL && d->dv_xname[0] != '\0' ? d->dv_xname : "wlan", f, ap);
	va_end(ap);
}

int
lx_ratelimit(void)
{
	static unsigned long since;
	static int n;

	if (jiffies - since > 5 * hz) {
		since = jiffies;
		n = 0;
	}
	return (n++ < 10);
}

void *
lx_krealloc(const void *o, size_t n, gfp_t f)
{
	size_t was = o != NULL ? freetnu_malloc_size(o) : 0;
	void *p = kmalloc(n, f);

	if (p == NULL)
		return (NULL);
	memcpy(p, o, min(was, n));
	if (n > was && (f & __GFP_ZERO))
		memset((char *)p + was, 0, n - was);
	kfree(o);
	return (p);
}

struct kmem_cache *
lx_kmem_cache(size_t n)
{
	struct kmem_cache *c = kzalloc(sizeof(*c), GFP_KERNEL);

	if (c != NULL)
		c->size = n;
	return (c);
}

/* ---- memory that goes with a device ---- */

int
lx_devm_add(struct device *d, void *p, void (*undo)(void *))
{
	struct lx_res *r = malloc(sizeof(*r), M_DEVBUF, M_NOWAIT | M_ZERO);

	if (r == NULL) {
		undo(p);
		return (-ENOMEM);
	}
	r->p = p;
	r->undo = undo;
	r->next = lx_device(d)->res;
	lx_device(d)->res = r;
	return (0);
}

static void mem_undo(void *p) { kfree(p); }

void *
lx_devm_alloc(struct device *d, size_t n)
{
	void *p = kzalloc(n, GFP_KERNEL);

	return (p != NULL && lx_devm_add(d, p, mem_undo) == 0 ? p : NULL);
}

/* It has been given back by hand. */
void
lx_devm_forget(struct device *d, void *p)
{
	struct lx_res **q, *r;

	for (q = &lx_device(d)->res; (r = *q) != NULL; q = &r->next)
		if (r->p == p) {
			*q = r->next;
			free(r, M_DEVBUF, sizeof(*r));
			break;
		}
}

void
lx_devm_free(struct device *d, void *p)
{
	if (p == NULL)
		return;
	lx_devm_forget(d, p);
	kfree(p);
}

/* The last one first. */
void
lx_devm_release(struct device *d)
{
	struct lx_res *r;

	while ((r = lx_device(d)->res) != NULL) {
		lx_device(d)->res = r->next;
		r->undo(r->p);
		free(r, M_DEVBUF, sizeof(*r));
	}
}

char *
lx_devm_kasprintf(struct device *d, const char *f, ...)
{
	va_list ap;
	char *p;
	int n;

	va_start(ap, f);
	n = lx_vsnprintf(NULL, 0, f, ap);
	va_end(ap);
	if ((p = lx_devm_alloc(d, n + 1)) == NULL)
		return (NULL);
	va_start(ap, f);
	lx_vsnprintf(p, n + 1, f, ap);
	va_end(ap);
	return (p);
}

/* ---- time ---- */

/*
 * Whoever waits by itself keeps the kernel lock, and the whole system stands
 * still. So: only in an interrupt, under a spinlock, and for a moment. That
 * the level is raised (splnet(), around all that the network code asks for)
 * says nothing: OpenBSD's code sleeps there, and tsleep() lowers it meanwhile.
 */
static int
may_sleep(void)
{
	return (!cold && freetnu_can_sleep() && curcpu()->ci_mutex_level == 0 && freetnu_softintr_state() == 0);
}

static void
spin(unsigned long us)
{
	for (; us > 1000; us -= 1000)
		delay(1000);
	delay(us);
}

void
lx_usleep(unsigned long us)
{
	static struct proc *who;
	static uint64_t from, last;
	static int nobody;
	uint64_t now;

	if (!may_sleep()) {
		spin(us);
		return;
	}
	if (us < 50) {
		/* one that asks again and again, for what an interrupt or another thread does, lets them */
		now = nsecuptime();
		if (who != curproc || now - last > 100 * 1000) {
			who = curproc;
			from = now;
		}
		if (now - from < 500 * 1000) {
			spin(us);
			last = nsecuptime();
			return;
		}
	}
	tsleep_nsec(&nobody, PWAIT, "lxsleep", (uint64_t)us * 1000);
	last = nsecuptime();
}

/*
 * In Linux this keeps one processor busy, and calibrations of radios wait so
 * for tenths of a second. Not in the middle of what a reader (RCU) does.
 */
void
lx_mdelay(unsigned long ms)
{
	if (lx_rcu_readers == 0)
		lx_usleep(ms * 1000);
	else
		spin(ms * 1000);
}

/* ---- RCU ---- */

volatile unsigned int lx_rcu_readers;

/* Readers do not sleep: if there is one, it is who calls, or a mistake. */
void
synchronize_rcu(void)
{
	static int once;
	int i;

	for (i = 0; lx_rcu_readers != 0 && i < 100; i++)
		lx_usleep(1000);
	if (lx_rcu_readers != 0 && !once) {
		once = 1;
		printf("wlan: a reader (RCU) that does not end\n");
	}
}

static struct rcu_head *rcu_later;
static void
rcu_run(void *arg)
{
	struct rcu_head *h;

	synchronize_rcu();
	while ((h = rcu_later) != NULL) {
		rcu_later = h->next;
		h->func(h);
	}
}
static struct task rcu_task = TASK_INITIALIZER(rcu_run, NULL);

void
call_rcu(struct rcu_head *h, void (*f)(struct rcu_head *))
{
	h->func = f;
	h->next = rcu_later;
	rcu_later = h;
	task_add(systq, &rcu_task);
}

void rcu_barrier(void) { taskq_barrier(systq); }

struct free_later { struct rcu_head h; void *p; };
static void
free_run(struct rcu_head *h)
{
	struct free_later *l = container_of(h, struct free_later, h);

	kfree(l->p);
	free(l, M_DEVBUF, sizeof(*l));
}

void
lx_kfree_rcu(void *p)
{
	struct free_later *l;

	if (p == NULL)
		return;
	l = malloc(sizeof(*l), M_DEVBUF, M_NOWAIT);
	if (l == NULL)
		return;		/* (better lost than used after) */
	l->p = p;
	call_rcu(&l->h, free_run);
}

/* ---- firmware ---- */

struct lx_fw { struct firmware fw; uint8_t *mem; size_t len; };

int
lx_request_firmware(const struct firmware **fwp, const char *name, struct device *d, int warn)
{
	struct lx_fw *f;
	int error;

	*fwp = NULL;
	f = malloc(sizeof(*f), M_DEVBUF, M_NOWAIT | M_ZERO);
	if (f == NULL)
		return (-ENOMEM);
	error = freetnu_firmware(name, &f->mem, &f->len);
	if (error != 0) {
		if (warn)
			printf("%s: the firmware file %s is not there (error %d)\n",
			    d != NULL ? d->dv_xname : "wlan", name, error);
		free(f, M_DEVBUF, sizeof(*f));
		return (-ENOENT);
	}
	f->fw.data = f->mem;
	f->fw.size = f->len;
	*fwp = &f->fw;
	return (0);
}

void
release_firmware(const struct firmware *fw)
{
	struct lx_fw *f;

	if (fw == NULL)
		return;
	f = container_of(__UNCONST(fw), struct lx_fw, fw);
	freetnu_free(f->mem, f->len, 16);
	free(f, M_DEVBUF, sizeof(*f));
}

struct fw_later { struct work_struct work; char name[96]; struct device *d; int warn; void *arg; void (*then)(const struct firmware *, void *); };
static void
fw_later_run(struct work_struct *w)
{
	struct fw_later *l = container_of(w, struct fw_later, work);
	const struct firmware *fw;

	lx_request_firmware(&fw, l->name, l->d, l->warn);
	l->then(fw, l->arg);
	kfree(l);
}

int
lx_request_firmware_later(const char *name, struct device *d, int warn, void *arg, void (*then)(const struct firmware *, void *))
{
	struct fw_later *l = kzalloc(sizeof(*l), GFP_KERNEL);

	if (l == NULL)
		return (-ENOMEM);
	strlcpy(l->name, name, sizeof(l->name));
	l->d = d;
	l->warn = warn;
	l->arg = arg;
	l->then = then;
	INIT_WORK(&l->work, fw_later_run);
	schedule_work(&l->work);
	return (0);
}

/* ---- and others ---- */

u32
lx_crc32_le(u32 c, const void *p, size_t n)
{
	const uint8_t *b = p;
	int i;

	while (n-- > 0) {
		c ^= *b++;
		for (i = 0; i < 8; i++)
			c = (c >> 1) ^ (c & 1 ? 0xedb88320 : 0);
	}
	return (c);
}

void *
lx_memchr_inv(const void *p, int c, size_t n)
{
	const uint8_t *b = p;

	for (; n > 0; n--, b++)
		if (*b != (uint8_t)c)
			return (__UNCONST(b));
	return (NULL);
}

void
lx_sort(void *base, size_t n, size_t size, int (*cmp)(const void *, const void *), void (*swp)(void *, void *, int))
{
	uint8_t *b = base, t;
	size_t i, j, k;

	/* (lists of a few dozen) */
	for (i = 1; i < n; i++)
		for (j = i; j > 0 && cmp(b + (j - 1) * size, b + j * size) > 0; j--)
			for (k = 0; k < size; k++) {
				t = b[(j - 1) * size + k];
				b[(j - 1) * size + k] = b[j * size + k];
				b[j * size + k] = t;
			}
}

static int
within(const char *have, const char *want)
{
	size_t n = strlen(want);

	for (; *have != '\0'; have++)
		if (strncmp(have, want, n) == 0)
			return (1);
	return (n == 0);
}

const struct dmi_system_id *
lx_dmi_first_match(const struct dmi_system_id *l)
{
	extern char *hw_vendor, *hw_prod;
	char want[80];
	int i, ok;

	for (; l->matches[0].slot != DMI_NONE; l++) {
		for (ok = 1, i = 0; ok && i < nitems(l->matches) && l->matches[i].slot != DMI_NONE; i++) {
			const char *have = l->matches[i].slot == DMI_SYS_VENDOR ? hw_vendor : l->matches[i].slot == DMI_PRODUCT_NAME ? hw_prod : NULL;

			strlcpy(want, l->matches[i].substr, sizeof(want));
			ok = have != NULL && within(have, want);
		}
		if (ok)
			return (l);
	}
	return (NULL);
}

char *
lx_kvasprintf(int flags, const char *f, va_list ap)
{
	va_list again;
	char *b;
	int n;

	va_copy(again, ap);
	n = lx_vsnprintf(NULL, 0, f, again);
	va_end(again);
	b = kmalloc(n + 1, flags);
	if (b != NULL)
		lx_vsnprintf(b, n + 1, f, ap);
	return (b);
}

char *
lx_kasprintf(int flags, const char *f, ...)
{
	va_list ap;
	char *b;

	va_start(ap, f);
	b = lx_kvasprintf(flags, f, ap);
	va_end(ap);
	return (b);
}

/* "00 11 22 ...  ascii" */
int
hex_dump_to_buffer(const void *p, size_t n, int row, int group, char *b, size_t size, bool ascii)
{
	const uint8_t *d = p;
	int i, at = 0;

	n = min_t(size_t, n, row);
	for (i = 0; i < n; i++)
		at += lx_scnprintf(b + at, size - at, "%02x ", d[i]);
	if (ascii) {
		at += lx_scnprintf(b + at, size - at, " ");
		for (i = 0; i < n; i++)
			at += lx_scnprintf(b + at, size - at, "%c", d[i] >= 32 && d[i] < 127 ? d[i] : '.');
	}
	return (at);
}

int
lx_strcasecmp(const char *a, const char *b)
{
	int x, y;

	do {
		x = *a++, y = *b++;
		if (x >= 'A' && x <= 'Z')
			x += 32;
		if (y >= 'A' && y <= 'Z')
			y += 32;
	} while (x == y && x != 0);
	return (x - y);
}
