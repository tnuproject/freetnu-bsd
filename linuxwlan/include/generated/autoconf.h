/* What the wireless drivers from Linux are built with. */
#define CONFIG_64BIT		1
#define CONFIG_HZ		HZ
#if defined(__amd64__)
#define CONFIG_X86		1
#define CONFIG_X86_64		1
#elif defined(__aarch64__)
#define CONFIG_ARM64		1
#endif
#define CONFIG_PCI		1
