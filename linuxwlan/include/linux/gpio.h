/* Pins of a system on a chip: a card's own are its driver's affair. */
#ifndef _LINUX_GPIO_H
#define _LINUX_GPIO_H
#define GPIOF_IN		1
#define GPIOF_OUT_INIT_LOW	0
#define GPIOF_OUT_INIT_HIGH	2
#define gpio_is_valid(n)	(false)
#define gpio_request_one(n, f, l) (-ENODEV)
#define devm_gpio_request_one(d, n, f, l) (-ENODEV)
#define gpio_free(n)		do { } while (0)
#define gpio_get_value(n)	(0)
#define gpio_set_value(n, v)	do { } while (0)
#endif
