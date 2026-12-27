/* Calibration data in a chip of a board that a device tree describes: none here. */
#ifndef _LINUX_NVMEM_CONSUMER_H
#define _LINUX_NVMEM_CONSUMER_H
struct nvmem_cell;
#define devm_nvmem_cell_get(d, n)	((struct nvmem_cell *)ERR_PTR(-ENOENT))
#define nvmem_cell_get(d, n)		((struct nvmem_cell *)ERR_PTR(-ENOENT))
#define of_nvmem_cell_get(n, s)		((struct nvmem_cell *)ERR_PTR(-ENOENT))
#define nvmem_cell_read(c, l)		((void *)ERR_PTR(-ENOENT))
#define nvmem_cell_put(c)		do { } while (0)
#endif
