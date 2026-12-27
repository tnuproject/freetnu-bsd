/*
 * Pages whose users are counted. Intel's cards receive into some thousand
 * of them, more than the arena below 4 GiB should give; these come from
 * all of memory, in runs of 32 that begin at a multiple of their size. The
 * first page of a run tells about the others. A "page" is its address.
 */
#include "../include/lx.h"
#include <linux/mm.h>
#include <linux/netdevice.h>
#include <freetnu.h>

#define RUN	32
#define RUN_MAGIC 0x70616765
struct run {
	struct list_head list;		/* those with a free page */
	u32		 magic, used;	/* a bit for each page */
	u16		 users[RUN];
	u8		 order[RUN];
};
static struct list_head runs = LIST_HEAD_INIT(runs);
static int empty;			/* runs without a used page */

static struct run *
run_new(void)
{
	uint64_t pa = freetnu_contig_alloc(RUN, RUN, ~0ULL);
	struct run *r = pa != 0 ? freetnu_phystov(pa) : freetnu_low_alloc(RUN, RUN);

	if (r == NULL)
		return (NULL);
	memset(r, 0, sizeof(*r));
	r->magic = RUN_MAGIC;
	r->used = 1;
	list_add(&r->list, &runs);
	empty++;
	return (r);
}

static void
run_free(struct run *r)
{
	list_del(&r->list);
	r->magic = 0;
	empty--;
	if (!freetnu_contig_free(freetnu_vtophys(r), RUN))
		freetnu_low_free(r, RUN);
}

static struct run *
run_of(const void *v, int *i)
{
	struct run *r = (struct run *)((vaddr_t)v & ~(vaddr_t)(RUN * PAGE_SIZE - 1));

	*i = atop((vaddr_t)v - (vaddr_t)r);
	KASSERT(r->magic == RUN_MAGIC && r->users[*i] != 0);
	return (r);
}

struct vm_page *
lx_pages(gfp_t f, unsigned int order)
{
	unsigned int n = 1U << order, i;
	u32 bits = (u32)((1ULL << n) - 1);
	struct run *r;
	char *p;

	if (order > 3)
		return (NULL);
	list_for_each_entry(r, &runs, list)
		for (i = n; i < RUN; i += n)
			if ((r->used & bits << i) == 0)
				goto found;
	if ((r = run_new()) == NULL)
		return (NULL);
	i = n;
found:
	if (r->used == 1)
		empty--;
	r->used |= bits << i;
	r->users[i] = 1;
	r->order[i] = order;
	if (r->used == ~0U)
		list_del_init(&r->list);
	p = (char *)r + ptoa(i);
	if (f & __GFP_ZERO)
		memset(p, 0, ptoa(n));
	return ((struct vm_page *)p);
}

void
lx_page_get(void *v)
{
	int i;
	struct run *r = run_of(v, &i);

	KASSERT(r->users[i] != 0xffff);
	r->users[i]++;
}

void
lx_page_put(void *v)
{
	struct run *r;
	int i;

	if (v == NULL)
		return;
	r = run_of(v, &i);
	if (--r->users[i] != 0)
		return;
	if (r->used == ~0U)
		list_add(&r->list, &runs);
	r->used &= ~((u32)((1ULL << (1U << r->order[i])) - 1) << i);
	if (r->used == 1 && ++empty > 2)
		run_free(r);
}
