/* FreeTNU: ELF files, as the System V ABI has them. BSD 2-Clause license, see LICENSE. */
#ifndef _FREETNU_LINUX_ELF_H
#define _FREETNU_LINUX_ELF_H
#include <linux/types.h>

typedef u32 Elf32_Off;

#define ELFMAG			"\177ELF"
#define SELFMAG			4

struct elf32_hdr {
	unsigned char e_ident[16];
	u16 e_type;
	u16 e_machine;
	u32 e_version;
	u32 e_entry;
	u32 e_phoff;
	u32 e_shoff;
	u32 e_flags;
	u16 e_ehsize;
	u16 e_phentsize;
	u16 e_phnum;
	u16 e_shentsize;
	u16 e_shnum;
	u16 e_shstrndx;
};

struct elf32_shdr {
	u32 sh_name;
	u32 sh_type;
	u32 sh_flags;
	u32 sh_addr;
	u32 sh_offset;
	u32 sh_size;
	u32 sh_link;
	u32 sh_info;
	u32 sh_addralign;
	u32 sh_entsize;
};

struct elf64_hdr {
	unsigned char e_ident[16];
	u16 e_type;
	u16 e_machine;
	u32 e_version;
	u64 e_entry;
	u64 e_phoff;
	u64 e_shoff;
	u32 e_flags;
	u16 e_ehsize;
	u16 e_phentsize;
	u16 e_phnum;
	u16 e_shentsize;
	u16 e_shnum;
	u16 e_shstrndx;
};

struct elf64_shdr {
	u32 sh_name;
	u32 sh_type;
	u64 sh_flags;
	u64 sh_addr;
	u64 sh_offset;
	u64 sh_size;
	u32 sh_link;
	u32 sh_info;
	u64 sh_addralign;
	u64 sh_entsize;
};

#define SHT_PROGBITS		1
#define SHT_STRTAB		3

#define SHF_ALLOC		0x2
#define SHF_STRINGS		0x20
#define SHF_OS_NONCONFORMING	0x100
#define SHF_MASKOS		0x0ff00000
#define SHF_MASKPROC		0xf0000000
#endif
