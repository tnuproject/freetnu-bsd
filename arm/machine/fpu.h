/* The kernel's C code does not touch the vector registers. */
#ifndef _MACHINE_FPU_H_
#define _MACHINE_FPU_H_
struct savefpu {
	u_int64_t fp_regs[66];
};
#endif
