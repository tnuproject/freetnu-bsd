#ifndef _LX_LINUX_LEDS_H
#define _LX_LINUX_LEDS_H
#include <linux/types.h>
enum led_brightness { LED_OFF = 0, LED_ON = 1, LED_FULL = 255 };
struct led_classdev { const char *name; int brightness, max_brightness; const char *default_trigger; void (*brightness_set)(struct led_classdev *, enum led_brightness); int (*brightness_set_blocking)(struct led_classdev *, enum led_brightness); int (*blink_set)(struct led_classdev *, unsigned long *, unsigned long *); struct device *dev; };
struct led_trigger { const char *name; };
struct gpio_led { const char *name, *default_trigger; unsigned int gpio, active_low : 1, retain_state_suspended : 1, panic_indicator : 1, default_state : 2; };
#define led_classdev_register(d, l)	0
#define devm_led_classdev_register(d, l) 0
#define led_classdev_unregister(l)	do { } while (0)
#define led_set_brightness(l, b)	do { } while (0)
#endif
