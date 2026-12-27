#ifndef _LX_REGMAP_H
#define _LX_REGMAP_H
/* (what boards that are no PCs have) */
struct regmap;
#define regmap_read(m, r, v)	((void)(v), -ENODEV)
#define regmap_write(m, r, v)	((void)(v), -ENODEV)
#define regmap_update_bits(m, r, k, v)	((void)(v), -ENODEV)
#endif
