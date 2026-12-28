/*
 * FreeTNU: how the card's firmware is to divide what the card has. FreeBSD has
 * these files in modules, with the firmware; here they are in the driver, so
 * that a card starts with the firmware that is in its own memory, and only
 * one that is too old asks for a file (cxgb4/t5fw.bin and the like).
 */
#include <sys/param.h>
#include <sys/firmware.h>
#include <sys/kernel.h>

#define FILE(n)								\
	__asm__(".pushsection .rodata\n"				\
	    #n ": .incbin \"firmware/" #n ".txt\"\n"			\
	    #n "_end: .byte 0\n.popsection");				\
	extern const char n[], n##_end[]

FILE(t4fw_cfg);
FILE(t5fw_cfg);
FILE(t6fw_cfg);

static void
cxgbe_files(void *x)
{
	firmware_register("t4fw_cfg", t4fw_cfg, t4fw_cfg_end - t4fw_cfg, 0, NULL);
	firmware_register("t5fw_cfg", t5fw_cfg, t5fw_cfg_end - t5fw_cfg, 0, NULL);
	firmware_register("t6fw_cfg", t6fw_cfg, t6fw_cfg_end - t6fw_cfg, 0, NULL);
}
SYSINIT(cxgbe_files, 0, SI_ORDER_FIRST, cxgbe_files, NULL);
