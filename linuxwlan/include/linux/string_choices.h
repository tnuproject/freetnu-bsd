#ifndef _LX_STRING_CHOICES_H
#define _LX_STRING_CHOICES_H
#include "../../../dev/pci/drm/include/linux/string_choices.h"

static inline const char *str_true_false(bool x) { return (x ? "true" : "false"); }

#endif
