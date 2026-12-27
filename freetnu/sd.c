/*
 * SCSI disks, for the block layer of the FreeTNU kernel
 * (kernel/src/drivers/block/scsi.rs): in the place of OpenBSD's scsi/sd.c,
 * which sits below disklabels and the buffer cache. One command at a time,
 * polled: the block layer may ask from where nothing can sleep.
 */
#include <sys/param.h>
#include <sys/systm.h>
#include <sys/buf.h>
#include <sys/device.h>
#include <sys/malloc.h>
#include <sys/pool.h>

#include <scsi/scsi_all.h>
#include <scsi/scsi_disk.h>
#include <scsi/scsiconf.h>

#include <freetnu.h>

#define SD_FLAGS	(SCSI_POLL | SCSI_NOSLEEP)
#define SD_MAXXFER	MAXPHYS

int	freetnu_sd_polls;

/* no driver may count on being the one of the root disk (sdmmc.c asks) */
struct device	*rootdv;

void
minphys(struct buf *bp)
{
	if (bp->b_bcount > MAXPHYS)
		bp->b_bcount = MAXPHYS;
}

struct freetnu_sd {
	struct device		 sc_dev;
	struct scsi_link	*sc_link;
	uint64_t		 sc_blocks;
	uint32_t		 sc_secsize;
	uint32_t		 sc_maxxfer;
	int			 sc_readonly;
	int			 sc_dying;
};

/* in Rust: a disk is there, a disk is gone */
void	freetnu_disk_add(struct freetnu_sd *);
void	freetnu_disk_remove(struct freetnu_sd *);

int	freetnu_sd_rw(struct freetnu_sd *, int, uint64_t, uint32_t, void *);
int	freetnu_sd_flush(struct freetnu_sd *);
uint64_t freetnu_sd_info(struct freetnu_sd *, int, char *, size_t);

int	sdmatch(struct device *, void *, void *);
void	sdattach(struct device *, struct device *, void *);
int	sddetach(struct device *, int);
int	sdactivate(struct device *, int);

const struct cfattach sd_ca = {
	sizeof(struct freetnu_sd), sdmatch, sdattach, sddetach,
	sdactivate
};

struct cfdriver sd_cd = {
	NULL, "sd", DV_DISK
};

const struct scsi_inquiry_pattern sd_patterns[] = {
	{T_DIRECT, T_FIXED,	"", "", ""},
	{T_DIRECT, T_REMOV,	"", "", ""},
	{T_RDIRECT, T_FIXED,	"", "", ""},
	{T_RDIRECT, T_REMOV,	"", "", ""},
	{T_OPTICAL, T_FIXED,	"", "", ""},
	{T_OPTICAL, T_REMOV,	"", "", ""},
};

int
sdmatch(struct device *parent, void *match, void *aux)
{
	struct scsi_attach_args *sa = aux;
	int priority;

	(void)scsi_inqmatch(&sa->sa_sc_link->inqdata, sd_patterns,
	    nitems(sd_patterns), sizeof(sd_patterns[0]), &priority);
	return (priority);
}

static int
sd_capacity(struct freetnu_sd *sc)
{
	struct scsi_read_cap_data *c10;
	struct scsi_read_cap_data_16 *c16;
	int error;

	sc->sc_blocks = 0;
	c10 = dma_alloc(sizeof(*c10), PR_NOWAIT | PR_ZERO);
	if (c10 == NULL)
		return (ENOMEM);
	error = scsi_read_cap_10(sc->sc_link, c10, SD_FLAGS | SCSI_SILENT);
	if (error == 0) {
		sc->sc_blocks = (uint64_t)_4btol(c10->addr) + 1;
		sc->sc_secsize = _4btol(c10->length);
	}
	dma_free(c10, sizeof(*c10));
	if (error == 0 && sc->sc_blocks <= 0xffffffffULL)
		return (0);

	/* more than 2^32 blocks, or a disk that only knows the long form */
	c16 = dma_alloc(sizeof(*c16), PR_NOWAIT | PR_ZERO);
	if (c16 == NULL)
		return (ENOMEM);
	error = scsi_read_cap_16(sc->sc_link, c16, SD_FLAGS | SCSI_SILENT);
	if (error == 0) {
		sc->sc_blocks = _8btol(c16->addr) + 1;
		sc->sc_secsize = _4btol(c16->length);
	}
	dma_free(c16, sizeof(*c16));
	return (error);
}

void
sdattach(struct device *parent, struct device *self, void *aux)
{
	struct freetnu_sd *sc = (struct freetnu_sd *)self;
	struct scsi_attach_args *sa = aux;
	struct scsi_link *link = sa->sa_sc_link;
	union scsi_mode_sense_buf *ms;
	void *page = NULL;
	struct buf bp;
	int big;

	printf("\n");
	sc->sc_link = link;
	link->device_softc = sc;

	/* some have to be told to spin up */
	scsi_test_unit_ready(link, TEST_READY_RETRIES * 3,
	    SD_FLAGS | SCSI_IGNORE_ILLEGAL_REQUEST | SCSI_IGNORE_MEDIA_CHANGE |
	    SCSI_SILENT);
	if (!ISSET(link->flags, SDEV_REMOVABLE))
		scsi_start(link, SSS_START, SD_FLAGS |
		    SCSI_IGNORE_ILLEGAL_REQUEST | SCSI_IGNORE_MEDIA_CHANGE |
		    SCSI_SILENT);
	if (sd_capacity(sc) != 0 || sc->sc_blocks == 0) {
		printf("%s: it does not say how large it is\n",
		    sc->sc_dev.dv_xname);
		return;
	}
	if (sc->sc_secsize < 512 || sc->sc_secsize > 4096 ||
	    (sc->sc_secsize & (sc->sc_secsize - 1)) != 0) {
		printf("%s: sectors of %u bytes: not supported\n",
		    sc->sc_dev.dv_xname, sc->sc_secsize);
		return;
	}

	/* write protected? */
	ms = dma_alloc(sizeof(*ms), PR_NOWAIT | PR_ZERO);
	if (ms != NULL) {
		if (scsi_do_mode_sense(link, 0, ms, &page, 1,
		    SD_FLAGS | SCSI_SILENT, &big) == 0)
			sc->sc_readonly = ((big ? ms->hdr_big.dev_spec :
			    ms->hdr.dev_spec) & SMH_DSP_WRITE_PROT) != 0;
		dma_free(ms, sizeof(*ms));
	}

	/* what the controller takes at once */
	memset(&bp, 0, sizeof(bp));
	bp.b_bcount = SD_MAXXFER;
	if (link->bus->sb_adapter->dev_minphys != NULL)
		link->bus->sb_adapter->dev_minphys(&bp, link);
	sc->sc_maxxfer = MIN(bp.b_bcount, SD_MAXXFER) & ~4095;
	if (sc->sc_maxxfer == 0)
		sc->sc_maxxfer = 4096;

	freetnu_disk_add(sc);
}

int
sddetach(struct device *self, int flags)
{
	struct freetnu_sd *sc = (struct freetnu_sd *)self;

	sc->sc_dying = 1;
	freetnu_disk_remove(sc);
	return (0);
}

/* Read or write: `buf` has count * secsize bytes. 0, or an error. */
int
freetnu_sd_rw(struct freetnu_sd *sc, int write, uint64_t lba, uint32_t count,
    void *buf)
{
	struct scsi_rw_10 *c10;
	struct scsi_rw_16 *c16;
	struct scsi_xfer *xs;
	int error;

	if (sc->sc_dying)
		return (ENXIO);
	xs = scsi_xs_get(sc->sc_link, SD_FLAGS |
	    (write ? SCSI_DATA_OUT : SCSI_DATA_IN));
	if (xs == NULL)
		return (ENOMEM);
	if (lba + count > 0xffffffffULL || count > 0xffff) {
		c16 = (struct scsi_rw_16 *)&xs->cmd;
		c16->opcode = write ? WRITE_16 : READ_16;
		_lto8b(lba, c16->addr);
		_lto4b(count, c16->length);
		xs->cmdlen = sizeof(*c16);
	} else {
		c10 = (struct scsi_rw_10 *)&xs->cmd;
		c10->opcode = write ? WRITE_10 : READ_10;
		_lto4b(lba, c10->addr);
		_lto2b(count, c10->length);
		xs->cmdlen = sizeof(*c10);
	}
	xs->data = buf;
	xs->datalen = count * sc->sc_secsize;
	xs->timeout = 60000;
	freetnu_sd_polls++;
	error = scsi_xs_sync(xs);
	freetnu_sd_polls--;
	if (error == 0 && xs->resid != 0)
		error = EIO;
	if (error != 0)
		printf("%s: %s %u blocks at %llu failed: %d (%d, status %#x, "
		    "%zu bytes left)\n", sc->sc_dev.dv_xname,
		    write ? "writing" : "reading", count, lba, error,
		    xs->error, xs->status, xs->resid);
	scsi_xs_put(xs);
	return (error);
}

int
freetnu_sd_flush(struct freetnu_sd *sc)
{
	struct scsi_synchronize_cache *cmd;
	struct scsi_xfer *xs;
	int error;

	if (sc->sc_dying)
		return (ENXIO);
	if (ISSET(sc->sc_link->quirks, SDEV_NOSYNCCACHE))
		return (0);
	/* (who does not know the command has no cache) */
	xs = scsi_xs_get(sc->sc_link, SD_FLAGS | SCSI_IGNORE_ILLEGAL_REQUEST);
	if (xs == NULL)
		return (ENOMEM);
	cmd = (struct scsi_synchronize_cache *)&xs->cmd;
	cmd->opcode = SYNCHRONIZE_CACHE;
	xs->cmdlen = sizeof(*cmd);
	xs->timeout = 100000;
	freetnu_sd_polls++;
	error = scsi_xs_sync(xs);
	freetnu_sd_polls--;
	scsi_xs_put(xs);
	return (error);
}

/*
 * The machine goes to sleep, or is awake: the disk stops, or turns again,
 * while its controller still answers.
 */
int
sdactivate(struct device *self, int act)
{
	struct freetnu_sd *sc = (struct freetnu_sd *)self;

	if (act == DVACT_DEACTIVATE)
		sc->sc_dying = 1;
	if (sc->sc_dying || sc->sc_blocks == 0)
		return (0);
	if (act == DVACT_SUSPEND || act == DVACT_POWERDOWN)
		freetnu_sd_flush(sc);
	if ((act == DVACT_SUSPEND || act == DVACT_RESUME) &&
	    !ISSET(sc->sc_link->flags, SDEV_REMOVABLE))
		scsi_start(sc->sc_link, act == DVACT_RESUME ? SSS_START :
		    SSS_STOP, SD_FLAGS | SCSI_IGNORE_ILLEGAL_REQUEST |
		    SCSI_IGNORE_NOT_READY | SCSI_IGNORE_MEDIA_CHANGE |
		    SCSI_SILENT);
	return (0);
}

/*
 * What the block layer wants to know: 0 blocks, 1 bytes of a block, 2 bytes
 * at once, 3 read-only; into `buf`: 4 vendor and product, 5 serial number,
 * 6 the controller it is on.
 */
uint64_t
freetnu_sd_info(struct freetnu_sd *sc, int what, char *buf, size_t len)
{
	struct scsi_inquiry_data *inq = &sc->sc_link->inqdata;
	struct devid *id = sc->sc_link->id;
	struct device *ctl;
	char vendor[33], product[65];

	switch (what) {
	case 0:
		return (sc->sc_blocks);
	case 1:
		return (sc->sc_secsize);
	case 2:
		return (sc->sc_maxxfer);
	case 3:
		return (sc->sc_readonly);
	case 4:
		scsi_strvis(vendor, inq->vendor, sizeof(inq->vendor));
		scsi_strvis(product, inq->product, sizeof(inq->product));
		snprintf(buf, len, "%s %s", vendor, product);
		break;
	case 5:
		if (len == 0)
			break;
		buf[0] = '\0';
		if (id != NULL && id->d_type == DEVID_SERIAL)
			strlcpy(buf, (char *)(id + 1),
			    MIN(len, (size_t)id->d_len + 1));
		break;
	case 6:
		ctl = sc->sc_dev.dv_parent->dv_parent;
		strlcpy(buf, ctl != NULL ? ctl->dv_xname : "", len);
		break;
	}
	return (0);
}
