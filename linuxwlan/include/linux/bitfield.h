/*
 * A field of a register, by its mask; and the same in a word of the wire
 * (le32p_replace_bits and its family).
 */
#ifndef _LINUX_BITFIELD_H
#define _LINUX_BITFIELD_H

#include <linux/types.h>
#include <asm/byteorder.h>

#define __bf_shf(x)		(__builtin_ffsll(x) - 1)
#define FIELD_MAX(m)		((typeof(m))((m) >> __bf_shf(m)))
#define FIELD_FIT(m, v)		(!((((typeof(m))(v)) << __bf_shf(m)) & ~(m)))
#define FIELD_PREP(m, v)	(((typeof(m))(v) << __bf_shf(m)) & (m))
#define FIELD_PREP_CONST(m, v)	FIELD_PREP(m, v)
#define FIELD_GET(m, v)		((typeof(m))(((v) & (m)) >> __bf_shf(m)))
#define FIELD_MODIFY(m, p, v)	(*(p) = (*(p) & ~(m)) | FIELD_PREP(m, v))
#define field_prep(m, v)	FIELD_PREP(m, v)
#define field_get(m, v)		FIELD_GET(m, v)

static __always_inline u64 field_multiplier(u64 f) { return (f & -f); }
static __always_inline u64 field_mask(u64 f) { return (f / field_multiplier(f)); }
#define field_max(f)		((typeof(f))field_mask(f))

#define __BF(name, wire, host, to, from)					\
static __always_inline wire name##_encode_bits(host v, host f)			\
{ return (to((host)((v & field_mask(f)) * field_multiplier(f)))); }		\
static __always_inline wire name##_replace_bits(wire old, host v, host f)	\
{ return ((old & ~to(f)) | name##_encode_bits(v, f)); }				\
static __always_inline void name##p_replace_bits(wire *p, host v, host f)	\
{ *p = (*p & ~to(f)) | name##_encode_bits(v, f); }				\
static __always_inline host name##_get_bits(wire v, host f)			\
{ return ((from(v) & f) / field_multiplier(f)); }
#define __BF_SAME(x) (x)
__BF(u8, u8, u8, __BF_SAME, __BF_SAME)
__BF(u16, u16, u16, __BF_SAME, __BF_SAME)
__BF(u32, u32, u32, __BF_SAME, __BF_SAME)
__BF(u64, u64, u64, __BF_SAME, __BF_SAME)
__BF(le16, __le16, u16, cpu_to_le16, le16_to_cpu)
__BF(le32, __le32, u32, cpu_to_le32, le32_to_cpu)
__BF(le64, __le64, u64, cpu_to_le64, le64_to_cpu)
__BF(be16, __be16, u16, cpu_to_be16, be16_to_cpu)
__BF(be32, __be32, u32, cpu_to_be32, be32_to_cpu)
#undef __BF
#undef __BF_SAME

#endif
