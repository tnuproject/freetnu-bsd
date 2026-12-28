/*
 * Pages: core/page.c. A "page" is its address, so what page_frag_alloc()
 * and the like give (never at the beginning of a page) can be passed as
 * one too, and lx_frag_free() takes both.
 */
#ifndef _LX_LINUX_MM_H
#define _LX_LINUX_MM_H
#include_next <linux/mm.h>
#include <linux/gfp.h>

struct vm_page	*lx_pages(gfp_t, unsigned int);
void	 lx_page_get(void *);
void	 lx_page_put(void *);
void	 lx_frag_free(void *);
#undef alloc_page
#undef dev_alloc_pages
#undef page_address
#undef virt_to_head_page
#undef virt_to_page
#undef put_page
#undef get_page
#define alloc_pages(g, o)	lx_pages(g, o)
#define alloc_page(g)		lx_pages(g, 0)
#define dev_alloc_pages(o)	lx_pages(GFP_ATOMIC, o)
#define __free_pages(p, o)	lx_page_put(p)
#define __free_page(p)		lx_page_put(p)
#define free_pages(a, o)	lx_page_put((void *)(a))
#define free_page(a)		lx_page_put((void *)(a))
#define __get_free_page(g)	((unsigned long)lx_pages(g, 0))
#define page_address(p)		((void *)(p))
#define virt_to_head_page(v)	((struct vm_page *)(v))
#define virt_to_page(v)		((struct vm_page *)trunc_page((vaddr_t)(v)))
#define get_page(p)		lx_page_get(p)
#define put_page(p)		lx_frag_free(p)
#endif
