/*
 * FreeTNU's: ranges in a tree by where they start. What Linux keeps besides,
 * the last end below each node, OpenBSD's trees do not: a search goes through
 * the ranges in order and stops at the first that starts too late.
 */
#ifndef _LINUX_INTERVAL_TREE_GENERIC_H
#define _LINUX_INTERVAL_TREE_GENERIC_H

#include <linux/rbtree.h>

#define INTERVAL_TREE_DEFINE(type, field, num, subtree, START, LAST, how, name)	\
										\
how void									\
name##_insert(type *new, struct rb_root_cached *root)				\
{										\
	struct rb_node **at = &root->rb_root.rb_node, *up = NULL;		\
										\
	while (*at != NULL) {							\
		up = *at;							\
		if (START(new) < START(rb_entry(up, type, field)))		\
			at = &up->rb_left;					\
		else								\
			at = &up->rb_right;					\
	}									\
	rb_link_node(&new->field, up, at);					\
	rb_insert_color_cached(&new->field, root, false);			\
}										\
										\
how void									\
name##_remove(type *old, struct rb_root_cached *root)				\
{										\
	rb_erase_cached(&old->field, root);					\
}										\
										\
how type *									\
name##_from(struct rb_node *rb, num start, num last)				\
{										\
	for (; rb != NULL; rb = rb_next(rb)) {					\
		type *n = rb_entry(rb, type, field);				\
										\
		if (START(n) > last)						\
			break;							\
		if (LAST(n) >= start)						\
			return n;						\
	}									\
	return NULL;								\
}										\
										\
how type *									\
name##_iter_first(struct rb_root_cached *root, num start, num last)		\
{										\
	return name##_from(rb_first_cached(root), start, last);			\
}										\
										\
how type *									\
name##_iter_next(type *n, num start, num last)					\
{										\
	return name##_from(rb_next(&n->field), start, last);			\
}

#endif
