/*
 * FreeTNU: the GPU's own processor (GSP), which runs NVIDIA's resource manager since Turing
 * Written from how nouveau uses it. BSD 2-Clause license, see LICENSE.
 */
#ifndef _FREETNU_NOUVEAU_INCLUDE_NVKM_SUBDEV_GSP_H
#define _FREETNU_NOUVEAU_INCLUDE_NVKM_SUBDEV_GSP_H
#include <core/falcon.h>
#include <core/firmware.h>

#define nvkm_gsp(p)		container_of((p), struct nvkm_gsp, subdev)

#define GSP_PAGE_SHIFT		12
#define GSP_PAGE_SIZE		BIT(GSP_PAGE_SHIFT)

/* memory that both sides see */
struct nvkm_gsp_mem {
	struct device *dev;
	size_t size;
	void *data;
	dma_addr_t addr;
};

/* page tables of three levels, for what is too big to be in one piece */
struct nvkm_gsp_radix3 {
	struct nvkm_gsp_mem lvl0;
	struct nvkm_gsp_mem lvl1;
	struct sg_table lvl2;
};

/* what the sender of a call does about the answer */
enum nvkm_gsp_rpc_reply_policy {
	NVKM_GSP_RPC_REPLY_NOWAIT = 0,	/* nothing */
	NVKM_GSP_RPC_REPLY_NOSEQ,	/* nothing, and the call is not counted */
	NVKM_GSP_RPC_REPLY_RECV,	/* wait for it and look at it */
	NVKM_GSP_RPC_REPLY_POLL,	/* wait for it and forget it */
};

typedef int (*nvkm_gsp_msg_ntfy_func)(void *priv, u32 fn, void *repv, u32 repc);

struct nvkm_gsp_event;
typedef void (*nvkm_gsp_event_func)(struct nvkm_gsp_event *, void *repv, u32 repc);

/* the things that the resource manager keeps: clients, devices, channels, ... */
struct nvkm_gsp_object {
	struct nvkm_gsp_client *client;		/* none: it does not exist */
	struct nvkm_gsp_object *parent;
	u32 handle;
};

struct nvkm_gsp_client {
	struct nvkm_gsp_object object;
	struct nvkm_gsp *gsp;
	struct list_head events;
};

struct nvkm_gsp_device {
	struct nvkm_gsp_object object;
	struct nvkm_gsp_object subdevice;
};

struct nvkm_gsp_event {
	struct nvkm_gsp_device *device;
	u32 id;
	nvkm_gsp_event_func func;
	struct nvkm_gsp_object object;
	struct list_head head;
};

struct nvkm_gsp {
	const struct nvkm_gsp_func *func;
	struct nvkm_subdev subdev;
	struct nvkm_falcon falcon;

	struct {
		/* files */
		const struct firmware *rm;
		const struct firmware *bl;
		const struct firmware *fmc;
		struct {
			const struct firmware *load;
			const struct firmware *unload;
		} booter;

		/* of the card's own BIOS */
		struct {
			struct nvkm_falcon_fw sb;
		} falcon;
	} fws;

	/* the resource manager, in pieces, and what finds them */
	struct nvkm_firmware fw;
	struct nvkm_gsp_mem sig;
	struct nvkm_gsp_radix3 radix3;

	/* since Hopper: what checks and starts it */
	struct {
		struct nvkm_gsp_mem fw;
		u8 *hash;
		u8 *pkey;
		u8 *sig;
		struct nvkm_gsp_mem args;
	} fmc;

	/* before: the same */
	struct {
		struct nvkm_falcon_fw load;
		struct nvkm_falcon_fw unload;
	} booter;

	struct {
		struct nvkm_gsp_mem fw;
		u32 code_offset;
		u32 data_offset;
		u32 manifest_offset;
		u32 app_version;
	} boot;

	/* where everything is in the card's memory */
	struct {
		u64 size;
		struct {
			u64 addr;
			u64 size;
			struct {
				u64 addr;
				u64 size;
			} vga_workspace;
		} bios;
		struct {
			u64 addr;
			u64 size;
			struct {
				u64 addr;
				u64 size;
			} frts, boot, elf, heap;
		} wpr2;
		struct {
			u64 addr;
			u64 size;
		} heap;
		u64 rsvd_size;

		struct {
			u64 addr;
			u64 size;
		} region[16];
		int region_nr;
	} fb;

	struct nvkm_gsp_mem wpr_meta;

	/* its state while the computer sleeps */
	struct {
		struct sg_table sgt;
		struct nvkm_gsp_radix3 radix3;
		struct nvkm_gsp_mem meta;
		struct sg_table fbsr;
	} sr;

	/* what it writes about itself */
	struct nvkm_gsp_mem libos;
	struct nvkm_gsp_mem loginit;
	struct nvkm_gsp_mem logintr;
	struct nvkm_gsp_mem logrm;
	struct nvkm_gsp_mem rmargs;

	/* the queues of calls and answers */
	struct {
		struct nvkm_gsp_mem mem;
		struct {
			int nr;
			u32 size;
			u64 *ptr;
		} ptes;
		struct {
			u32 size;
			void *ptr;
		} cmdq, msgq;
	} shm;

	struct nvkm_gsp_cmdq {
		struct rwlock mutex;
		u32 cnt;
		u32 seq;
		u32 *wptr;
		u32 *rptr;
	} cmdq;

	struct nvkm_gsp_msgq {
		struct rwlock mutex;
		u32 cnt;
		u32 *wptr;
		u32 *rptr;

		struct nvkm_gsp_msgq_ntfy {
			u32 fn;
			nvkm_gsp_msg_ntfy_func func;
			void *priv;
		} ntfy[16];
		int ntfy_nr;
		struct work_struct work;
	} msgq;

	u32 rpc_seq;
	bool running;

	/* what it says about the card */
	struct {
		struct nvkm_gsp_client client;
		struct nvkm_gsp_device device;
	} internal;

	struct {
		enum nvkm_subdev_type type;
		int inst;
		u32 stall;
		u32 nonstall;
	} intr[96];
	int intr_nr;

	struct {
		u64 rm_bar1_pdb;
		u64 rm_bar2_pdb;
	} bar;

	struct {
		u8 gpcs;
		u8 tpcs;
	} gr;

	struct nvkm_rm *rm;

	struct {
		struct rwlock mutex;
		struct idr idr;
	} client_id;

	/* settings for it, like a registry's */
	struct list_head registry_list;
	size_t registry_rpc_size;
};

/* does the GPU's own processor run it? */
#define nvkm_gsp_rm(gsp)	((gsp) && (gsp)->rm)

int ad102_gsp_new(struct nvkm_device *device, enum nvkm_subdev_type type, int inst, struct nvkm_gsp **pgsp);
int nvkm_gsp_intr_nonstall(struct nvkm_gsp *gsp, enum nvkm_subdev_type type, int inst);
int nvkm_gsp_intr_stall(struct nvkm_gsp *gsp, enum nvkm_subdev_type type, int inst);
int ga100_gsp_new(struct nvkm_device *device, enum nvkm_subdev_type type, int inst, struct nvkm_gsp **pgsp);
int ga102_gsp_new(struct nvkm_device *device, enum nvkm_subdev_type type, int inst, struct nvkm_gsp **pgsp);
int gb100_gsp_new(struct nvkm_device *device, enum nvkm_subdev_type type, int inst, struct nvkm_gsp **pgsp);
int gb202_gsp_new(struct nvkm_device *device, enum nvkm_subdev_type type, int inst, struct nvkm_gsp **pgsp);
int gh100_gsp_new(struct nvkm_device *device, enum nvkm_subdev_type type, int inst, struct nvkm_gsp **pgsp);
int gv100_gsp_new(struct nvkm_device *device, enum nvkm_subdev_type type, int inst, struct nvkm_gsp **pgsp);
void nvkm_gsp_client_dtor(struct nvkm_gsp_client *client);
int nvkm_gsp_client_ctor(struct nvkm_gsp *gsp, struct nvkm_gsp_client *client);
void nvkm_gsp_mem_dtor(struct nvkm_gsp_mem *mem);
int nvkm_gsp_mem_ctor(struct nvkm_gsp *gsp, size_t size, struct nvkm_gsp_mem *mem);
void nvkm_gsp_sg_free(struct nvkm_device *device, struct sg_table *sgt);
int nvkm_gsp_sg(struct nvkm_device *device, u64 size, struct sg_table *sgt);
int tu102_gsp_new(struct nvkm_device *device, enum nvkm_subdev_type type, int inst, struct nvkm_gsp **pgsp);
int tu116_gsp_new(struct nvkm_device *device, enum nvkm_subdev_type type, int inst, struct nvkm_gsp **pgsp);

#include <rm/rm.h>

/* A call: get room for what is asked, fill it in, send it. "rd" is one that asks
 * nothing and has an answer, which "done" frees; "wr" is one without an answer. */
static inline void *
nvkm_gsp_rpc_get(struct nvkm_gsp *gsp, u32 fn, u32 argc)
{
	return gsp->rm->api->rpc->get(gsp, fn, argc);
}

static inline void *
nvkm_gsp_rpc_push(struct nvkm_gsp *gsp, void *argv, enum nvkm_gsp_rpc_reply_policy policy, u32 repc)
{
	return gsp->rm->api->rpc->push(gsp, argv, policy, repc);
}

static inline void *
nvkm_gsp_rpc_rd(struct nvkm_gsp *gsp, u32 fn, u32 argc)
{
	void *argv = nvkm_gsp_rpc_get(gsp, fn, argc);

	if (IS_ERR_OR_NULL(argv))
		return argv;
	return nvkm_gsp_rpc_push(gsp, argv, NVKM_GSP_RPC_REPLY_RECV, argc);
}

static inline int
nvkm_gsp_rpc_wr(struct nvkm_gsp *gsp, void *argv, enum nvkm_gsp_rpc_reply_policy policy)
{
	void *repv = nvkm_gsp_rpc_push(gsp, argv, policy, 0);

	return IS_ERR(repv) ? PTR_ERR(repv) : 0;
}

static inline void
nvkm_gsp_rpc_done(struct nvkm_gsp *gsp, void *repv)
{
	gsp->rm->api->rpc->done(gsp, repv);
}

/* the same for a method of an object */
static inline void *
nvkm_gsp_rm_ctrl_get(struct nvkm_gsp_object *object, u32 cmd, u32 argc)
{
	return object->client->gsp->rm->api->ctrl->get(object, cmd, argc);
}

static inline int
nvkm_gsp_rm_ctrl_push(struct nvkm_gsp_object *object, void *argv, u32 repc)
{
	return object->client->gsp->rm->api->ctrl->push(object, argv, repc);
}

static inline void *
nvkm_gsp_rm_ctrl_rd(struct nvkm_gsp_object *object, u32 cmd, u32 repc)
{
	void *argv = nvkm_gsp_rm_ctrl_get(object, cmd, repc);
	int ret;

	if (IS_ERR(argv))
		return argv;
	ret = nvkm_gsp_rm_ctrl_push(object, &argv, repc);
	if (ret) {
		/* there may be an answer that says what went wrong */
		if (argv)
			object->client->gsp->rm->api->ctrl->done(object, argv);
		return ERR_PTR(ret);
	}
	return argv ?: ERR_PTR(-EIO);
}

static inline int
nvkm_gsp_rm_ctrl_wr(struct nvkm_gsp_object *object, void *argv)
{
	return nvkm_gsp_rm_ctrl_push(object, &argv, 0);
}

static inline void
nvkm_gsp_rm_ctrl_done(struct nvkm_gsp_object *object, void *repv)
{
	object->client->gsp->rm->api->ctrl->done(object, repv);
}

/* and to make an object, below `parent` and with a number that we choose */
static inline void *
nvkm_gsp_rm_alloc_get(struct nvkm_gsp_object *parent, u32 handle, u32 oclass, u32 argc,
    struct nvkm_gsp_object *object)
{
	void *argv;

	object->client = parent->client;
	object->parent = parent;
	object->handle = handle;
	argv = object->client->gsp->rm->api->alloc->get(object, oclass, argc);
	if (IS_ERR(argv))
		object->client = NULL;
	return argv;
}

static inline void *
nvkm_gsp_rm_alloc_push(struct nvkm_gsp_object *object, void *argv)
{
	void *repv = object->client->gsp->rm->api->alloc->push(object, argv);

	if (IS_ERR(repv))
		object->client = NULL;
	return repv;
}

static inline int
nvkm_gsp_rm_alloc_wr(struct nvkm_gsp_object *object, void *argv)
{
	void *repv = nvkm_gsp_rm_alloc_push(object, argv);

	return IS_ERR(repv) ? PTR_ERR(repv) : 0;
}

static inline int
nvkm_gsp_rm_alloc(struct nvkm_gsp_object *parent, u32 handle, u32 oclass, u32 argc,
    struct nvkm_gsp_object *object)
{
	void *argv = nvkm_gsp_rm_alloc_get(parent, handle, oclass, argc, object);

	if (IS_ERR_OR_NULL(argv))
		return argv ? PTR_ERR(argv) : -EIO;
	return nvkm_gsp_rm_alloc_wr(object, argv);
}

static inline int
nvkm_gsp_rm_free(struct nvkm_gsp_object *object)
{
	int ret = 0;

	if (object->client) {
		ret = object->client->gsp->rm->api->alloc->free(object);
		object->client = NULL;
	}
	return ret;
}

static inline void
nvkm_gsp_device_dtor(struct nvkm_gsp_device *device)
{
	if (device->object.client)
		device->object.client->gsp->rm->api->device->dtor(device);
}

static inline int
nvkm_gsp_client_device_ctor(struct nvkm_gsp *gsp, struct nvkm_gsp_client *client,
    struct nvkm_gsp_device *device)
{
	int ret = nvkm_gsp_client_ctor(gsp, client);

	if (ret)
		return ret;
	ret = gsp->rm->api->device->ctor(client, device);
	if (ret)
		nvkm_gsp_client_dtor(client);
	return ret;
}

static inline int
nvkm_gsp_device_event_ctor(struct nvkm_gsp_device *device, u32 handle, u32 id,
    nvkm_gsp_event_func func, struct nvkm_gsp_event *event)
{
	return device->object.client->gsp->rm->api->device->event.ctor(device, handle, id, func, event);
}

static inline void
nvkm_gsp_event_dtor(struct nvkm_gsp_event *event)
{
	if (event->device)
		event->device->object.client->gsp->rm->api->device->event.dtor(event);
}
#endif
