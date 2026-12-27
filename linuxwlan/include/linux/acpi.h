/*
 * The few things Wi-Fi drivers ask of ACPI: tables of power limits a maker
 * left in the firmware. (core/kpi.c)
 */
#ifndef _LINUX_ACPI_H
#define _LINUX_ACPI_H
#include <linux/types.h>
#include <linux/uuid.h>
#ifndef GUID_INIT
#define GUID_INIT(a, b, c, d0, d1, d2, d3, d4, d5, d6, d7)			\
	((guid_t){{ (a) & 0xff, (a) >> 8 & 0xff, (a) >> 16 & 0xff, (a) >> 24 & 0xff,	\
	(b) & 0xff, (b) >> 8 & 0xff, (c) & 0xff, (c) >> 8 & 0xff, d0, d1, d2, d3, d4, d5, d6, d7 }})
#endif
#define ACPI_HANDLE(d)			NULL
#define ACPI_COMPANION(d)		NULL
#define ACPI_PTR(p)			NULL
typedef void *acpi_handle;
typedef unsigned int acpi_status;
typedef u64 acpi_size;
typedef unsigned int acpi_object_type;
#define AE_OK				0
#define AE_NOT_FOUND			5
#define ACPI_SUCCESS(s)			((s) == 0)
#define ACPI_FAILURE(s)			((s) != 0)
#define ACPI_TYPE_ANY			0
#define ACPI_TYPE_INTEGER		1
#define ACPI_TYPE_STRING		2
#define ACPI_TYPE_BUFFER		3
#define ACPI_TYPE_PACKAGE		4
#define ACPI_ALLOCATE_BUFFER		((acpi_size)-1)
union acpi_object {
	acpi_object_type type;
	struct { acpi_object_type type; u64 value; } integer;
	struct { acpi_object_type type; u32 length; char *pointer; } string;
	struct { acpi_object_type type; u32 length; u8 *pointer; } buffer;
	struct { acpi_object_type type; u32 count; union acpi_object *elements; } package;
};
struct acpi_buffer { acpi_size length; void *pointer; };
struct acpi_object_list { u32 count; union acpi_object *pointer; };
struct acpi_device;
#define acpi_evaluate_dsm(h, g, r, f, a)		((union acpi_object *)NULL)
#define acpi_evaluate_dsm_typed(h, g, r, f, a, t)	((union acpi_object *)NULL)
#define acpi_check_dsm(h, g, r, f)			false
#define acpi_get_handle(h, n, o)			AE_NOT_FOUND
#define acpi_evaluate_object(h, n, a, b)		AE_NOT_FOUND
#define acpi_evaluate_integer(h, n, a, v)		AE_NOT_FOUND
#define acpi_has_method(h, n)				false
#define ACPI_FREE(p)					kfree(p)
#define acpi_dev_get_first_match_dev(a, b, c)		((struct acpi_device *)NULL)
#endif
