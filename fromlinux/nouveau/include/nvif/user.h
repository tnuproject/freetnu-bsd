/*
 * FreeTNU: the page of the GPU that programs ring
 * Written from how nouveau uses it. BSD 2-Clause license, see LICENSE.
 */
#ifndef _FREETNU_NOUVEAU_INCLUDE_NVIF_USER_H
#define _FREETNU_NOUVEAU_INCLUDE_NVIF_USER_H
#include <nvif/object.h>

struct nvif_device;

struct nvif_user {
	const struct nvif_user_func *func;
	struct nvif_object object;
};

struct nvif_user_func {
	void (*doorbell)(struct nvif_user *, u32 token);
	u64 (*time)(struct nvif_user *);
};

int nvif_user_ctor(struct nvif_device *, const char *name);
void nvif_user_dtor(struct nvif_device *);

extern const struct nvif_user_func nvif_userc361;
#endif
