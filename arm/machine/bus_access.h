/*
 * Reading and writing the registers of devices on 64-bit ARM, for
 * arch/amd64/amd64/bus_space.c. One plain instruction each, without changing
 * the address on the way: a host that emulates the device could not follow.
 * As on x86, a register is read before what comes after it is, and memory
 * written before a register is seen first.
 */
#define ARM_ACCESS(n, type, load, store, w)					\
static inline type get_##n(vaddr_t a)						\
{										\
	type v;									\
	__asm volatile(load " %" w "0, [%1]" : "=r" (v) : "r" (a) : "memory");	\
	return (v);								\
}										\
static inline void put_##n(vaddr_t a, type v)					\
{										\
	__asm volatile(store " %" w "0, [%1]" :: "r" (v), "r" (a) : "memory");	\
}										\
type x86_bus_space_mem_read_##n(bus_space_handle_t h, bus_size_t o)		\
{										\
	type v = get_##n(h + o);						\
	__asm volatile("dmb oshld" ::: "memory");				\
	return (v);								\
}										\
void x86_bus_space_mem_write_##n(bus_space_handle_t h, bus_size_t o, type v)	\
{										\
	__asm volatile("dmb oshst" ::: "memory");				\
	put_##n(h + o, v);							\
}										\
void x86_bus_space_mem_read_multi_##n(bus_space_handle_t h, bus_size_t o,	\
    type *p, bus_size_t c)							\
{										\
	while (c--)								\
		*p++ = get_##n(h + o);						\
	__asm volatile("dmb oshld" ::: "memory");				\
}										\
void x86_bus_space_mem_read_region_##n(bus_space_handle_t h, bus_size_t o,	\
    type *p, bus_size_t c)							\
{										\
	for (; c--; o += n)							\
		*p++ = get_##n(h + o);						\
	__asm volatile("dmb oshld" ::: "memory");				\
}										\
void x86_bus_space_mem_write_multi_##n(bus_space_handle_t h, bus_size_t o,	\
    const type *p, bus_size_t c)						\
{										\
	__asm volatile("dmb oshst" ::: "memory");				\
	while (c--)								\
		put_##n(h + o, *p++);						\
}										\
void x86_bus_space_mem_write_region_##n(bus_space_handle_t h, bus_size_t o,	\
    const type *p, bus_size_t c)						\
{										\
	__asm volatile("dmb oshst" ::: "memory");				\
	for (; c--; o += n)							\
		put_##n(h + o, *p++);						\
}										\
void x86_bus_space_mem_set_multi_##n(bus_space_handle_t h, bus_size_t o,	\
    type v, size_t c)								\
{										\
	__asm volatile("dmb oshst" ::: "memory");				\
	while (c--)								\
		put_##n(h + o, v);						\
}										\
void x86_bus_space_mem_set_region_##n(bus_space_handle_t h, bus_size_t o,	\
    type v, size_t c)								\
{										\
	__asm volatile("dmb oshst" ::: "memory");				\
	for (; c--; o += n)							\
		put_##n(h + o, v);						\
}										\
void x86_bus_space_mem_copy_##n(bus_space_handle_t h1, bus_size_t o1,		\
    bus_space_handle_t h2, bus_size_t o2, size_t c)				\
{										\
	vaddr_t a = h1 + o1, b = h2 + o2;					\
	if (a >= b)								\
		for (; c--; a += n, b += n)					\
			put_##n(b, get_##n(a));					\
	else									\
		while (c--)							\
			put_##n(b + c * n, get_##n(a + c * n));			\
}										\
/* (no ports: nothing is ever mapped there) */					\
type x86_bus_space_io_read_##n(bus_space_handle_t h, bus_size_t o) { return ((type)~0); } \
void x86_bus_space_io_write_##n(bus_space_handle_t h, bus_size_t o, type v) { } \
void x86_bus_space_io_read_multi_##n(bus_space_handle_t h, bus_size_t o, type *p, bus_size_t c) { } \
void x86_bus_space_io_read_region_##n(bus_space_handle_t h, bus_size_t o, type *p, bus_size_t c) { } \
void x86_bus_space_io_write_multi_##n(bus_space_handle_t h, bus_size_t o, const type *p, bus_size_t c) { } \
void x86_bus_space_io_write_region_##n(bus_space_handle_t h, bus_size_t o, const type *p, bus_size_t c) { } \
void x86_bus_space_io_set_multi_##n(bus_space_handle_t h, bus_size_t o, type v, size_t c) { } \
void x86_bus_space_io_set_region_##n(bus_space_handle_t h, bus_size_t o, type v, size_t c) { } \
void x86_bus_space_io_copy_##n(bus_space_handle_t h1, bus_size_t o1, bus_space_handle_t h2, bus_size_t o2, size_t c) { }

ARM_ACCESS(1, u_int8_t, "ldrb", "strb", "w")
ARM_ACCESS(2, u_int16_t, "ldrh", "strh", "w")
ARM_ACCESS(4, u_int32_t, "ldr", "str", "w")
ARM_ACCESS(8, u_int64_t, "ldr", "str", "x")

void *x86_bus_space_io_vaddr(bus_space_handle_t h) { return (NULL); }
paddr_t x86_bus_space_io_mmap(bus_addr_t addr, off_t off, int prot, int flags) { return (-1); }
