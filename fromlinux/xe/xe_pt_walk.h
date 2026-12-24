/*
 * FreeTNU: walking a page table tree of the Xe driver.
 *
 * Written for FreeTNU from the way xe_pt.c uses it (Linux's own version of
 * this file has a licence that cannot be used here). BSD 2-Clause license,
 * see LICENSE.
 */
#ifndef __XE_PT_WALK__
#define __XE_PT_WALK__

#include <linux/types.h>

/* what a callback wants done with the entry it was called for */
enum page_walk_action {
	ACTION_SUBTREE = 0,	/* go down into the table of the entry */
	ACTION_CONTINUE = 1,	/* the entry is dealt with: the next one */
	ACTION_AGAIN = 2,	/* call me again for the same entry */
};

/* A table. Both are NULL for one of the lowest level. */
struct xe_ptw {
	struct xe_ptw **children;	/* the tables below, as the GPU sees them */
	struct xe_ptw **staging;	/* and with the changes that are not made yet */
};

struct xe_pt_walk;

typedef int (*xe_pt_entry_fn)(struct xe_ptw *parent, pgoff_t offset,
			      unsigned int level, u64 addr, u64 next,
			      struct xe_ptw **child,
			      enum page_walk_action *action,
			      struct xe_pt_walk *walk);

struct xe_pt_walk_ops {
	xe_pt_entry_fn pt_entry;	/* before the table of an entry */
	xe_pt_entry_fn pt_post_descend;	/* and after it; may be missing */
};

struct xe_pt_walk {
	const struct xe_pt_walk_ops *ops;
	/* how many bits an entry of each level spans; a callback may change it
	 * for the levels below its own */
	const u64 *shifts;
	unsigned int max_level;		/* the highest level of shifts */
	bool shared_pt_mode;		/* only tables that others use too */
	bool staging;			/* follow staging, not children */
};

int xe_pt_walk_range(struct xe_ptw *parent, unsigned int level,
		     u64 addr, u64 end, struct xe_pt_walk *walk);
int xe_pt_walk_shared(struct xe_ptw *parent, unsigned int level,
		      u64 addr, u64 end, struct xe_pt_walk *walk);

/* Is addr..end exactly one entry of the level? */
static inline bool
xe_pt_covers(u64 addr, u64 end, unsigned int level, const struct xe_pt_walk *walk)
{
	u64 size = 1ull << walk->shifts[level];

	return end - addr == size && (addr & (size - 1)) == 0;
}

/* The place of addr's entry in its table. */
static inline pgoff_t
xe_pt_offset(u64 addr, unsigned int level, const struct xe_pt_walk *walk)
{
	u64 entry = addr >> walk->shifts[level];

	if (level < walk->max_level)
		entry &= (1ull << (walk->shifts[level + 1] - walk->shifts[level])) - 1;
	return entry;
}

/* How many entries of one table addr..end touches. */
static inline pgoff_t
xe_pt_num_entries(u64 addr, u64 end, unsigned int level, const struct xe_pt_walk *walk)
{
	unsigned int shift = walk->shifts[level];

	return end == addr ? 0 : ((end - 1) >> shift) - (addr >> shift) + 1;
}

#endif
