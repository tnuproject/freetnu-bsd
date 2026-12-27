/* What MediaTek's drivers show in /sys/kernel/debug: nothing here. */
#include "../../include/lx.h"
void mt7603_init_debugfs(void *d) { }
void mt76x02_init_debugfs(void *d) { }
int mt7615_init_debugfs(void *d) { return (0); }
int mt7921_init_debugfs(void *d) { return (0); }
int mt7925_init_debugfs(void *d) { return (0); }
