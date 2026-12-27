/* I/O ports: 64-bit ARM has none. */
#ifndef _MACHINE_PIO_H_
#define _MACHINE_PIO_H_
#define inb(port)		((void)(port), (u_int8_t)~0)
#define inw(port)		((void)(port), (u_int16_t)~0)
#define inl(port)		((void)(port), (u_int32_t)~0)
#define outb(port, v)		do { (void)(port); (void)(v); } while (0)
#define outw(port, v)		do { (void)(port); (void)(v); } while (0)
#define outl(port, v)		do { (void)(port); (void)(v); } while (0)
#endif
