/* Numbers for pointers. */
#include "../include/lx.h"
#include <linux/idr.h>

void idr_init(struct idr *t) { memset(t, 0, sizeof(*t)); }

void
idr_destroy(struct idr *t)
{
	kfree(t->slot);
	idr_init(t);
}

static int
grow(struct idr *t, int want, gfp_t f)
{
	int size = max(t->size * 2, 64);
	void **n;

	while (size <= want)
		size *= 2;
	if ((n = kcalloc(size, sizeof(*n), f)) == NULL)
		return (-ENOMEM);
	if (t->slot != NULL)
		memcpy(n, t->slot, t->size * sizeof(*n));
	kfree(t->slot);
	t->slot = n;
	t->size = size;
	return (0);
}

static int
place(struct idr *t, void *p, int from, int end, gfp_t f)
{
	int i, e;

	KASSERT(p != NULL && from >= 0);
	for (i = from; end <= 0 || i < end; i++) {
		if (i >= t->size && (e = grow(t, i, f)) != 0)
			return (e);
		if (t->slot[i] == NULL) {
			t->slot[i] = p;
			t->used++;
			return (i);
		}
	}
	return (-ENOSPC);
}

int idr_alloc(struct idr *t, void *p, int start, int end, gfp_t f) { return (place(t, p, start, end, f)); }

int
idr_alloc_cyclic(struct idr *t, void *p, int start, int end, gfp_t f)
{
	int i = place(t, p, max(start, t->next), end, f);

	if (i == -ENOSPC && t->next > start)
		i = place(t, p, start, t->next, f);
	if (i >= 0)
		t->next = i + 1;
	return (i);
}

void *idr_find(const struct idr *t, unsigned long i) { return (i < t->size ? t->slot[i] : NULL); }

void *
idr_remove(struct idr *t, unsigned long i)
{
	void *p = idr_find(t, i);

	if (p != NULL) {
		t->slot[i] = NULL;
		t->used--;
	}
	return (p);
}

void *
idr_replace(struct idr *t, void *p, unsigned long i)
{
	void *o = idr_find(t, i);

	if (o == NULL)
		return (ERR_PTR(-ENOENT));
	t->slot[i] = p;
	return (o);
}

int
idr_for_each(const struct idr *t, int (*f)(int, void *, void *), void *a)
{
	int i, e;

	for (i = 0; i < t->size; i++)
		if (t->slot[i] != NULL && (e = f(i, t->slot[i], a)) != 0)
			return (e);
	return (0);
}

void *
idr_get_next(struct idr *t, int *id)
{
	int i;

	for (i = max(*id, 0); i < t->size; i++)
		if (t->slot[i] != NULL) {
			*id = i;
			return (t->slot[i]);
		}
	return (NULL);
}
