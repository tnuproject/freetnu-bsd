/*
 * FreeTNU: falcons, the small processors inside the GPU, and their programs
 * Written from how nouveau uses it. BSD 2-Clause license, see LICENSE.
 */
#ifndef _FREETNU_NOUVEAU_INCLUDE_NVKM_CORE_FALCON_H
#define _FREETNU_NOUVEAU_INCLUDE_NVKM_CORE_FALCON_H
#include <core/firmware.h>
#include <engine/falcon.h>

/* the memories of a falcon */
enum nvkm_falcon_mem {
	IMEM,			/* code */
	DMEM,			/* data */
	EMEM,			/* data that the outside may always reach */
};

static inline const char *
nvkm_falcon_mem(enum nvkm_falcon_mem mem)
{
	switch (mem) {
	case IMEM: return "imem";
	case DMEM: return "dmem";
	case EMEM: return "emem";
	}
	return "?mem";
}

/* copy through its registers, `min` bytes at least and `max` at a time */
struct nvkm_falcon_func_pio {
	int min;
	int max;
	void (*wr_init)(struct nvkm_falcon *, u8 port, bool sec, u32 mem_base);
	void (*wr)(struct nvkm_falcon *, u8 port, const u8 *img, int len, u16 tag);
	void (*rd_init)(struct nvkm_falcon *, u8 port, u32 mem_base);
	void (*rd)(struct nvkm_falcon *, u8 port, const u8 *img, int len);
};

/* let it fetch by itself */
struct nvkm_falcon_func_dma {
	int (*init)(struct nvkm_falcon *, u64 dma_addr, int xfer_len, enum nvkm_falcon_mem, bool sec, u32 *cmd);
	void (*xfer)(struct nvkm_falcon *, u32 mem_base, u32 dma_base, u32 cmd);
	bool (*done)(struct nvkm_falcon *);
};

/* a program for a falcon, signed by NVIDIA where it needs secrets */
struct nvkm_falcon_fw {
	const struct nvkm_falcon_fw_func {
		int (*signature)(struct nvkm_falcon_fw *, u32 *sig_base_src);
		int (*reset)(struct nvkm_falcon_fw *);
		int (*setup)(struct nvkm_falcon_fw *);
		int (*load)(struct nvkm_falcon_fw *);
		int (*load_bld)(struct nvkm_falcon_fw *);
		int (*boot)(struct nvkm_falcon_fw *, u32 *mbox0, u32 *mbox1, u32 mbox0_ok, u32 irqsclr);
	} *func;
	struct nvkm_firmware fw;

	u32 sig_base_prd;	/* where its signatures are, and where one goes */
	u32 sig_base_dbg;
	u32 sig_base_img;
	u32 sig_size;
	int sig_nr;
	u8 *sigs;
	u32 fuse_ver;
	u32 engine_id;
	u32 ucode_id;

	u32 nmem_base_img;	/* code, not secure */
	u32 nmem_base;
	u32 nmem_size;
	u32 imem_base_img;	/* code, secure */
	u32 imem_base;
	u32 imem_size;
	u32 dmem_base_img;	/* data */
	u32 dmem_base;
	u32 dmem_size;
	u32 dmem_sign;

	u8 *boot;		/* the loader of old ones */
	u32 boot_size;
	u32 boot_addr;

	struct nvkm_falcon *falcon;
	struct nvkm_memory *inst;
	struct nvkm_vmm *vmm;
	struct nvkm_vma *vma;
};

/* in front of every message (RM_FLCN_QUEUE_HDR in NVIDIA's flcnifcmn.h) */
#define NV_FALCON_CMD_UNIT_ID_REWIND	0x00	/* read on from the start of the queue */
struct nvfw_falcon_cmd {
	u8 unit_id;
	u8 size;
	u8 ctrl_flags;
	u8 seq_id;
};

struct nvfw_falcon_msg {
	u8 unit_id;
	u8 size;
	u8 ctrl_flags;
	u8 seq_id;
};

struct nvkm_falcon_cmdq;
struct nvkm_falcon_msgq;
struct nvkm_falcon_qmgr;
typedef int (*nvkm_falcon_qmgr_callback)(void *priv, struct nvfw_falcon_msg *);

void nvkm_falcon_intr_retrigger(struct nvkm_falcon *falcon);
bool nvkm_falcon_riscv_active(struct nvkm_falcon *falcon);
int nvkm_falcon_dma_wr(struct nvkm_falcon *falcon, const u8 *img, u64 dma_addr, u32 dma_base, enum nvkm_falcon_mem mem_type, u32 mem_base, int len, bool sec);
int nvkm_falcon_pio_rd(struct nvkm_falcon *falcon, u8 port, enum nvkm_falcon_mem mem_type, u32 mem_base, const u8 *img, u32 img_base, int len);
int nvkm_falcon_pio_wr(struct nvkm_falcon *falcon, const u8 *img, u32 img_base, u8 port, enum nvkm_falcon_mem mem_type, u32 mem_base, int len, u16 tag, bool sec);
int nvkm_falcon_reset(struct nvkm_falcon *falcon);
void nvkm_falcon_dtor(struct nvkm_falcon *falcon);
int nvkm_falcon_ctor(const struct nvkm_falcon_func *func, struct nvkm_subdev *subdev, const char *name, u32 addr, struct nvkm_falcon *falcon);
int nvkm_falcon_cmdq_send(struct nvkm_falcon_cmdq *cmdq, struct nvfw_falcon_cmd *cmd, nvkm_falcon_qmgr_callback cb, void *priv, unsigned long timeout);
void nvkm_falcon_cmdq_fini(struct nvkm_falcon_cmdq *cmdq);
void nvkm_falcon_cmdq_init(struct nvkm_falcon_cmdq *cmdq, u32 index, u32 offset, u32 size);
void nvkm_falcon_cmdq_del(struct nvkm_falcon_cmdq **pcmdq);
int nvkm_falcon_cmdq_new(struct nvkm_falcon_qmgr *qmgr, const char *name, struct nvkm_falcon_cmdq **pcmdq);
int nvkm_falcon_fw_patch(struct nvkm_falcon_fw *fw);
int nvkm_falcon_fw_boot(struct nvkm_falcon_fw *fw, struct nvkm_subdev *user, bool release, u32 *pmbox0, u32 *pmbox1, u32 mbox0_ok, u32 irqsclr);
int nvkm_falcon_fw_oneinit(struct nvkm_falcon_fw *fw, struct nvkm_falcon *falcon, struct nvkm_vmm *vmm, struct nvkm_memory *inst);
void nvkm_falcon_fw_dtor(struct nvkm_falcon_fw *fw);
int nvkm_falcon_fw_sign(struct nvkm_falcon_fw *fw, u32 sig_base_img, u32 sig_size, const u8 *sigs, int sig_nr_prd, u32 sig_base_prd, int sig_nr_dbg, u32 sig_base_dbg);
int nvkm_falcon_fw_ctor(const struct nvkm_falcon_fw_func *func, const char *name, struct nvkm_device *device, bool dma, const void *src, u32 len, struct nvkm_falcon *falcon, struct nvkm_falcon_fw *fw);
int nvkm_falcon_fw_ctor_hs(const struct nvkm_falcon_fw_func *func, const char *name, struct nvkm_subdev *subdev, const char *bl, const char *img, int ver, struct nvkm_falcon *falcon, struct nvkm_falcon_fw *fw);
int nvkm_falcon_fw_ctor_hs_v2(const struct nvkm_falcon_fw_func *func, const char *name, struct nvkm_subdev *subdev, const char *img, int ver, struct nvkm_falcon *falcon, struct nvkm_falcon_fw *fw);
void ga100_flcn_intr_retrigger(struct nvkm_falcon *falcon);
int ga100_flcn_fw_signature(struct nvkm_falcon_fw *fw, u32 *src_base_src);
bool ga102_flcn_riscv_active(struct nvkm_falcon *falcon);
int ga102_flcn_reset_wait_mem_scrubbing(struct nvkm_falcon *falcon);
int ga102_flcn_reset_prep(struct nvkm_falcon *falcon);
int ga102_flcn_select(struct nvkm_falcon *falcon);
int ga102_flcn_fw_boot(struct nvkm_falcon_fw *fw, u32 *mbox0, u32 *mbox1, u32 mbox0_ok, u32 irqsclr);
int ga102_flcn_fw_load(struct nvkm_falcon_fw *fw);
extern const struct nvkm_falcon_func_dma ga102_flcn_dma;
extern const struct nvkm_falcon_fw_func ga102_flcn_fw;
void gm200_flcn_tracepc(struct nvkm_falcon *falcon);
int gm200_flcn_bind_stat(struct nvkm_falcon *falcon, bool intr);
void gm200_flcn_bind_inst(struct nvkm_falcon *falcon, int target, u64 addr);
int gm200_flcn_reset_wait_mem_scrubbing(struct nvkm_falcon *falcon);
int gm200_flcn_enable(struct nvkm_falcon *falcon);
int gm200_flcn_disable(struct nvkm_falcon *falcon);
int gm200_flcn_fw_boot(struct nvkm_falcon_fw *fw, u32 *pmbox0, u32 *pmbox1, u32 mbox0_ok, u32 irqsclr);
int gm200_flcn_fw_load(struct nvkm_falcon_fw *fw);
int gm200_flcn_fw_reset(struct nvkm_falcon_fw *fw);
int gm200_flcn_fw_signature(struct nvkm_falcon_fw *fw, u32 *sig_base_src);
extern const struct nvkm_falcon_func_pio gm200_flcn_dmem_pio;
extern const struct nvkm_falcon_func_pio gm200_flcn_imem_pio;
extern const struct nvkm_falcon_fw_func gm200_flcn_fw;
int gp102_flcn_reset_eng(struct nvkm_falcon *falcon);
extern const struct nvkm_falcon_func_pio gp102_flcn_emem_pio;
bool nvkm_falcon_msgq_empty(struct nvkm_falcon_msgq *msgq);
void nvkm_falcon_msgq_recv(struct nvkm_falcon_msgq *msgq);
int nvkm_falcon_msgq_recv_initmsg(struct nvkm_falcon_msgq *msgq, void *data, u32 size);
void nvkm_falcon_msgq_init(struct nvkm_falcon_msgq *msgq, u32 index, u32 offset, u32 size);
void nvkm_falcon_msgq_del(struct nvkm_falcon_msgq **pmsgq);
int nvkm_falcon_msgq_new(struct nvkm_falcon_qmgr *qmgr, const char *name, struct nvkm_falcon_msgq **pmsgq);
void nvkm_falcon_qmgr_del(struct nvkm_falcon_qmgr **pqmgr);
int nvkm_falcon_qmgr_new(struct nvkm_falcon *falcon, struct nvkm_falcon_qmgr **pqmgr);
bool tu102_flcn_riscv_active(struct nvkm_falcon *falcon);
void nvkm_falcon_v1_load_imem(struct nvkm_falcon *falcon, void *data, u32 start, u32 size, u16 tag, u8 port, bool secure);
void nvkm_falcon_v1_load_dmem(struct nvkm_falcon *falcon, void *data, u32 start, u32 size, u8 port);
void nvkm_falcon_v1_start(struct nvkm_falcon *falcon);

#define FLCN_PRINTK(t, l, p, f, a...) \
	nvkm_printk___((t)->owner, (t)->user, NV_DBG_##l, p, "%s:"f, (t)->name, ##a)
#define FLCN_DBG(t, f, a...)	FLCN_PRINTK((t), DEBUG, info, " "f"\n", ##a)
#define FLCN_ERR(t, f, a...)	FLCN_PRINTK((t), ERROR, err, " "f"\n", ##a)
#define FLCN_ERRON(t, c, f, a...) ({ bool _bad = !!(c); if (_bad) FLCN_ERR(t, f, ##a); _bad; })

#define FLCNFW_PRINTK(t, l, p, f, a...) FLCN_PRINTK((t)->falcon, l, p, "%s: "f"\n", (t)->fw.name, ##a)
#define FLCNFW_DBG(t, f, a...)	FLCNFW_PRINTK((t), DEBUG, info, f, ##a)
#define FLCNFW_ERR(t, f, a...)	FLCNFW_PRINTK((t), ERROR, err, f, ##a)
#endif
