/*
 * FreeTNU: secure boot of the GPU's processors, inside
 * Written from how nouveau uses it. BSD 2-Clause license, see LICENSE.
 */
#ifndef _FREETNU_NOUVEAU_NVKM_SUBDEV_ACR_PRIV_H
#define _FREETNU_NOUVEAU_NVKM_SUBDEV_ACR_PRIV_H
#include <subdev/acr.h>
#include <core/falcon.h>
struct lsb_header_tail;

/* programs that run with secrets, and the falcon that runs them */
enum nvkm_acr_hsf_id {
	NVKM_ACR_HSF_PMU,
	NVKM_ACR_HSF_SEC2,
	NVKM_ACR_HSF_GSP,
};

struct nvkm_acr_fwif {
	int version;
	int (*load)(struct nvkm_acr *, int ver, const struct nvkm_acr_fwif *);
	const struct nvkm_acr_func *func;
};

struct nvkm_acr_hsf_fwif {
	int version;
	int (*load)(struct nvkm_acr *, const char *bl, const char *fw, const char *name, int ver,
	    const struct nvkm_acr_hsf_fwif *);
	const struct nvkm_falcon_fw_func *func;
	enum nvkm_acr_hsf_id falcon_id;
	u32 boot_mbox0;		/* what it leaves in its mailbox when all went well */
	u32 intr_clear;
};

struct nvkm_acr_hsfw {
	struct nvkm_falcon_fw fw;
	enum nvkm_acr_hsf_id falcon_id;
	u32 boot_mbox0;
	u32 intr_clear;
	struct list_head head;
};

/* a program that those ones check, once it is in the protected memory */
struct nvkm_acr_lsf {
	const struct nvkm_acr_lsf_func *func;
	struct nvkm_falcon *falcon;
	enum nvkm_acr_lsf_id id;
	struct list_head head;
};

struct nvkm_acr_func {
	const struct nvkm_acr_hsf_fwif *load;
	const struct nvkm_acr_hsf_fwif *ahesasc;
	const struct nvkm_acr_hsf_fwif *asb;
	const struct nvkm_acr_hsf_fwif *unload;
	int (*wpr_parse)(struct nvkm_acr *);
	u32 (*wpr_layout)(struct nvkm_acr *);
	int (*wpr_alloc)(struct nvkm_acr *, u32 wpr_size);
	int (*wpr_build)(struct nvkm_acr *, struct nvkm_acr_lsf *rtos);
	int (*wpr_patch)(struct nvkm_acr *, s64 adjust);
	void (*wpr_check)(struct nvkm_acr *, u64 *start, u64 *limit);
	int (*init)(struct nvkm_acr *);
	u64 bootstrap_falcons;
};

int nvkm_acr_hsfw_boot(struct nvkm_acr *acr, const char *name);
int nvkm_acr_new_(const struct nvkm_acr_fwif *fwif, struct nvkm_device *device, enum nvkm_subdev_type type, int inst, struct nvkm_acr **pacr);
void ga100_acr_wpr_check(struct nvkm_acr *acr, u64 *start, u64 *limit);
int ga100_acr_hsfw_ctor(struct nvkm_acr *acr, const char *bl, const char *fw, const char *name, int ver, const struct nvkm_acr_hsf_fwif *fwif);
int gm200_acr_nofw(struct nvkm_acr *acr, int ver, const struct nvkm_acr_fwif *fwif);
int gm200_acr_init(struct nvkm_acr *acr);
void gm200_acr_wpr_check(struct nvkm_acr *acr, u64 *start, u64 *limit);
int gm200_acr_wpr_patch(struct nvkm_acr *acr, s64 adjust);
void gm200_acr_wpr_build_lsb_tail(struct nvkm_acr_lsfw *lsfw, struct lsb_header_tail *hdr);
int gm200_acr_wpr_build(struct nvkm_acr *acr, struct nvkm_acr_lsf *rtos);
u32 gm200_acr_wpr_layout(struct nvkm_acr *acr);
int gm200_acr_wpr_parse(struct nvkm_acr *acr);
int gm200_acr_hsfw_load_bld(struct nvkm_falcon_fw *fw);
int gm200_acr_hsfw_ctor(struct nvkm_acr *acr, const char *bl, const char *fw, const char *name, int ver, const struct nvkm_acr_hsf_fwif *fwif);
extern const struct nvkm_acr_func gm200_acr;
extern const struct nvkm_falcon_fw_func gm200_acr_unload_0;
int gm20b_acr_wpr_alloc(struct nvkm_acr *acr, u32 wpr_size);
int gm20b_acr_load(struct nvkm_acr *acr, int ver, const struct nvkm_acr_fwif *fwif);
extern const struct nvkm_falcon_fw_func gm20b_acr_load_0;
int gp102_acr_wpr_patch(struct nvkm_acr *acr, s64 adjust);
int gp102_acr_wpr_build_lsb(struct nvkm_acr *acr, struct nvkm_acr_lsfw *lsfw);
int gp102_acr_wpr_build(struct nvkm_acr *acr, struct nvkm_acr_lsf *rtos);
int gp102_acr_wpr_alloc(struct nvkm_acr *acr, u32 wpr_size);
u32 gp102_acr_wpr_layout(struct nvkm_acr *acr);
int gp102_acr_wpr_parse(struct nvkm_acr *acr);
int gp102_acr_load_setup(struct nvkm_falcon_fw *fw);
int gp102_acr_load(struct nvkm_acr *acr, int ver, const struct nvkm_acr_fwif *fwif);
int gp108_acr_hsfw_load_bld(struct nvkm_falcon_fw *fw);
extern const struct nvkm_falcon_fw_func gp108_acr_hsfw_0;
extern const struct nvkm_falcon_fw_func gp108_acr_load_0;
void nvkm_acr_lsfw_del(struct nvkm_acr_lsfw *lsfw);
void nvkm_acr_lsfw_del_all(struct nvkm_acr *acr);
struct nvkm_acr_lsfw *nvkm_acr_lsfw_add(const struct nvkm_acr_lsf_func *func, struct nvkm_acr *acr, struct nvkm_falcon *falcon, enum nvkm_acr_lsf_id id);
int tu102_acr_init(struct nvkm_acr *acr);
#endif
