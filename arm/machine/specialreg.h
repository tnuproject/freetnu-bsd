/* The registers of x86 that this describes are not there: a processor that has nothing. */
#ifndef _MACHINE_SPECIALREG_H_
#define _MACHINE_SPECIALREG_H_
#define CPUID(code, eax, ebx, ecx, edx)		do { (void)(code); (eax) = (ebx) = (ecx) = (edx) = 0; } while (0)
#define CPUID_LEAF(code, leaf, eax, ebx, ecx, edx) CPUID(code, eax, ebx, ecx, edx)
#endif
