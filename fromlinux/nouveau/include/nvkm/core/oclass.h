/*
 * FreeTNU: the classes of objects that a client may make
 * Written from how nouveau uses it. BSD 2-Clause license, see LICENSE.
 */
#ifndef _FREETNU_NOUVEAU_INCLUDE_NVKM_CORE_OCLASS_H
#define _FREETNU_NOUVEAU_INCLUDE_NVKM_CORE_OCLASS_H
#include <core/os.h>
#include <core/debug.h>

struct nvkm_client;
struct nvkm_engine;
struct nvkm_object;
struct nvkm_object_func;
struct nvkm_oclass;

typedef int (*nvkm_oclass_ctor)(const struct nvkm_oclass *, void *argv, u32 argc, struct nvkm_object **);

/* what is offered: a class with the versions of its arguments (-1, -1: any) */
struct nvkm_sclass {
	int minver;
	int maxver;
	s32 oclass;
	const struct nvkm_object_func *func;
	nvkm_oclass_ctor ctor;
};

/* the same while one is looked for and made */
struct nvkm_oclass {
	nvkm_oclass_ctor ctor;
	struct nvkm_sclass base;
	const void *priv;
	const void *engn;
	u32 handle;
	u64 object;
	struct nvkm_client *client;
	struct nvkm_object *parent;
	struct nvkm_engine *engine;
};
#endif
