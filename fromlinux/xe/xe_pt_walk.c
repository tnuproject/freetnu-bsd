/*
 * FreeTNU: walking a page table tree of the Xe driver. See xe_pt_walk.h.
 * BSD 2-Clause license, see LICENSE.
 */
#include <linux/kernel.h>

#include "xe_pt_walk.h"

/* The table an entry points at, as the walk is to see it. */
static struct xe_ptw *
below(struct xe_ptw *parent, pgoff_t offset, struct xe_pt_walk *walk)
{
	struct xe_ptw **tables = parent->children;

	if (walk->staging && parent->staging)
		tables = parent->staging;
	return tables ? tables[offset] : NULL;
}

/*
 * One entry: the callback, the table below, the callback for coming back.
 * The callback may put a table where there was none (it writes to the
 * parent itself and says so in *child).
 */
static int
entry(struct xe_ptw *parent, pgoff_t offset, unsigned int level,
      u64 addr, u64 next, struct xe_ptw *child, struct xe_pt_walk *walk)
{
	enum page_walk_action action;
	int err;

	do {
		action = ACTION_SUBTREE;
		err = walk->ops->pt_entry(parent, offset, level, addr, next,
					  &child, &action, walk);
		if (err)
			return err;
	} while (action == ACTION_AGAIN);

	if (action != ACTION_SUBTREE)
		return 0;
	if (child && level) {
		err = xe_pt_walk_range(child, level - 1, addr, next, walk);
		if (err)
			return err;
	}
	if (walk->ops->pt_post_descend)
		return walk->ops->pt_post_descend(parent, offset, level, addr,
						  next, &child, &action, walk);
	return 0;
}

/**
 * xe_pt_walk_range() - Call the callbacks for the entries of an address range.
 * @parent: The table to begin with.
 * @level: Its level; 0 is the lowest.
 * @addr: The first address, which @parent maps.
 * @end: The address after the last.
 * @walk: The callbacks and the shape of the tree.
 *
 * With @walk->shared_pt_mode, an entry that lies in the range as a whole is
 * passed over: what is below it belongs to the range alone.
 *
 * Return: 0, or the first error a callback gave.
 */
int
xe_pt_walk_range(struct xe_ptw *parent, unsigned int level,
		 u64 addr, u64 end, struct xe_pt_walk *walk)
{
	u64 size, next;
	int err;

	while (addr < end) {
		size = 1ull << walk->shifts[level];
		next = (addr & ~(size - 1)) + size;
		if (next > end || next < addr)
			next = end;

		if (walk->shared_pt_mode && xe_pt_covers(addr, next, level, walk)) {
			/* on to the last entry, the only other one that can
			 * be there in part */
			next = max(next, end & ~(size - 1));
		} else {
			pgoff_t offset = xe_pt_offset(addr, level, walk);

			err = entry(parent, offset, level, addr, next,
				    below(parent, offset, walk), walk);
			if (err)
				return err;
		}
		addr = next;
	}
	return 0;
}

/**
 * xe_pt_walk_shared() - Visit the tables a range shares with others.
 * @parent: The root of the tree.
 * @level: Its level.
 * @addr: The first address of the range.
 * @end: The address after the last.
 * @walk: The callbacks and the shape of the tree.
 *
 * What an unbind has to do: a table with nothing but the range in it goes
 * with the entry that points to it, so only the others need a visit. The
 * root is one of those. The callbacks are called for it as well, as if one
 * entry above it pointed to it; they are given the root both as the parent
 * and as the child.
 *
 * Return: 0, or the first error a callback gave.
 */
int
xe_pt_walk_shared(struct xe_ptw *parent, unsigned int level,
		  u64 addr, u64 end, struct xe_pt_walk *walk)
{
	walk->shared_pt_mode = true;
	return entry(parent, 0, level + 1, addr, end, parent, walk);
}
