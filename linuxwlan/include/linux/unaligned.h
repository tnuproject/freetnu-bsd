#ifndef _LINUX_UNALIGNED_H
#define _LINUX_UNALIGNED_H
#include <linux/types.h>
#include <asm/byteorder.h>
#undef get_unaligned
#undef put_unaligned
#undef get_unaligned_le16
#undef get_unaligned_le32
#undef get_unaligned_le64
#undef get_unaligned_be16
#undef get_unaligned_be32
#undef get_unaligned_be64
#undef get_unaligned_le24
#undef put_unaligned_le16
#undef put_unaligned_le32
#undef put_unaligned_le64
#undef put_unaligned_be16
#undef put_unaligned_be32
#undef put_unaligned_be64
#define __LX_UA(t) struct { t v; } __packed
#define get_unaligned(p)	(((const __LX_UA(typeof(*(p))) *)(p))->v)
#define put_unaligned(x, p)	(((__LX_UA(typeof(*(p))) *)(p))->v = (x))
static inline u16 get_unaligned_le16(const void *p) { return (le16_to_cpu(((const __LX_UA(__le16) *)p)->v)); }
static inline u32 get_unaligned_le32(const void *p) { return (le32_to_cpu(((const __LX_UA(__le32) *)p)->v)); }
static inline u64 get_unaligned_le64(const void *p) { return (le64_to_cpu(((const __LX_UA(__le64) *)p)->v)); }
static inline u16 get_unaligned_be16(const void *p) { return (be16_to_cpu(((const __LX_UA(__be16) *)p)->v)); }
static inline u32 get_unaligned_be32(const void *p) { return (be32_to_cpu(((const __LX_UA(__be32) *)p)->v)); }
static inline u64 get_unaligned_be64(const void *p) { return (be64_to_cpu(((const __LX_UA(__be64) *)p)->v)); }
static inline u32 get_unaligned_le24(const void *p) { const u8 *b = p; return (b[0] | b[1] << 8 | b[2] << 16); }
static inline void put_unaligned_le16(u16 v, void *p) { ((__LX_UA(__le16) *)p)->v = cpu_to_le16(v); }
static inline void put_unaligned_le32(u32 v, void *p) { ((__LX_UA(__le32) *)p)->v = cpu_to_le32(v); }
static inline void put_unaligned_le64(u64 v, void *p) { ((__LX_UA(__le64) *)p)->v = cpu_to_le64(v); }
static inline void put_unaligned_be16(u16 v, void *p) { ((__LX_UA(__be16) *)p)->v = cpu_to_be16(v); }
static inline void put_unaligned_be32(u32 v, void *p) { ((__LX_UA(__be32) *)p)->v = cpu_to_be32(v); }
static inline void put_unaligned_be64(u64 v, void *p) { ((__LX_UA(__be64) *)p)->v = cpu_to_be64(v); }
#endif
