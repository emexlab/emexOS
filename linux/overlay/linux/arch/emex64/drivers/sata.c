/* SPDX-License-Identifier: GPL-2.0 */

#include <linux/dma-mapping.h>
#include <linux/gfp.h>
#include <linux/init.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/spinlock.h>
#include <linux/unaligned.h>
#include <scsi/scsi.h>
#include <scsi/scsi_cmnd.h>
#include <scsi/scsi_device.h>
#include <scsi/scsi_host.h>
#include <asm/emex64.h>
#include <asm/io.h>
#include <asm/setup.h>

#define SATA_DEVICE			0x0001

#define SATA_CAP			0x00
#define SATA_GHC			0x08
#define SATA_PI				0x18
#define SATA_PORT(p)		(0x100 + (p) * 0x100)
#define PORT_SSTS			0x00
#define PORT_SECTORS		0x08
#define PORT_SECSZ			0x10
#define PORT_CLB			0x18
#define PORT_CMD			0x20
#define PORT_CI				0x28
#define PORT_IS				0x30
#define PORT_IE				0x38
#define PORT_SERR			0x40

#define GHC_RESET			(1 << 0)
#define SSTS_PRESENT		(1 << 0)
#define SSTS_RO				(1 << 1)
#define CMD_ST				(1 << 0)

#define ATA_READ_DMA_EXT	0x25
#define ATA_WRITE_DMA_EXT	0x35
#define ATA_FLUSH_CACHE_EXT	0xea
#define ATA_IDENTIFY		0xec

#define SLOT_DONE			(1 << 0)
#define SLOT_ERROR			(1 << 1)

#define SATA_ERR_MEDIA		5

#define SATA_PORTS			8
#define SATA_SECTOR			512

struct sata_slot {
	u64 opcode;
	u64 lba;
	u64 count;
	u64 buffer;
	u64 status;
	u64 bytes;
	u64 pad[2];
};

struct sata_port {
	unsigned long regs;
	struct sata_slot *slots;
	spinlock_t lock;
	u64 sectors;
	bool ro;
	char model[17];
};

static unsigned long sata_bar;
static struct sata_port *sata_ports[SATA_PORTS];

static int sata_command(struct sata_port *port, unsigned int opcode, u64 lba, u64 count, phys_addr_t buffer)
{
	struct sata_slot *slot = &port->slots[0];
	unsigned long status;

	slot->opcode = opcode;
	slot->lba = lba;
	slot->count = count;
	slot->buffer = buffer;
	slot->status = 0;
	slot->bytes = 0;
	mb();
	emex64_write(port->regs + PORT_CI, 1);
	while(emex64_read(port->regs + PORT_CI) & 1)
	{
		cpu_relax();
	}
	mb();
	emex64_write(port->regs + PORT_IS, ~0UL);
	status = READ_ONCE(slot->status);
	if(!(status & SLOT_DONE) || (status & SLOT_ERROR))
	{
		return ((status >> 8) & 0xff) ?: 4;
	}
	return 0;
}

static void sata_sense(struct scsi_cmnd *cmd, u8 key, u8 asc, u8 ascq)
{
	scsi_build_sense(cmd, 0, key, asc, ascq);
}

static void sata_reply(struct scsi_cmnd *cmd, const void *buf, unsigned int len)
{
	len = min(len, scsi_bufflen(cmd));
	scsi_sg_copy_from_buffer(cmd, buf, len);
	scsi_set_resid(cmd, scsi_bufflen(cmd) - len);
}

static void sata_inquiry(struct sata_port *port, struct scsi_cmnd *cmd)
{
	const u8 *cdb = cmd->cmnd;
	u8 buf[36] = {};

	if(cdb[1] & 1)
	{
		static const u8 pages[] = { 0x00, 0x00, 0x00, 0x01, 0x00 };
		if(cdb[2] != 0x00)
		{
			sata_sense(cmd, ILLEGAL_REQUEST, 0x24, 0);
			return;
		}
		sata_reply(cmd, pages, sizeof(pages));
		return;
	}
	buf[0] = TYPE_DISK;
	buf[2] = 0x05;
	buf[3] = 0x02;
	buf[4] = sizeof(buf) - 5;
	memcpy(&buf[8], "ATA     ", 8);
	memset(&buf[16], ' ', 16);
	memcpy(&buf[16], port->model, strnlen(port->model, 16));
	memcpy(&buf[32], "1.0 ", 4);
	sata_reply(cmd, buf, sizeof(buf));
}

static void sata_mode_sense(struct sata_port *port, struct scsi_cmnd *cmd)
{
	const u8 *cdb = cmd->cmnd;
	bool ten = cdb[0] == MODE_SENSE_10;
	unsigned int page = cdb[2] & 0x3f, hdr = ten ? 8 : 4, len;
	u8 buf[8 + 20] = {};
	u8 *caching = &buf[hdr];

	if(page != 0x08 && page != 0x3f)
	{
		sata_sense(cmd, ILLEGAL_REQUEST, 0x24, 0);
		return;
	}

	caching[0] = 0x08;
	caching[1] = 0x12;
	caching[2] = 0x04;	/* WCE */
	len = hdr + 20;
	if(ten)
	{
		put_unaligned_be16(len - 2, &buf[0]);
		buf[3] = port->ro ? 0x80 : 0;
	}
	else
	{
		buf[0] = len - 1;
		buf[2] = port->ro ? 0x80 : 0;
	}
	sata_reply(cmd, buf, len);
}

static void sata_read_capacity(struct sata_port *port, struct scsi_cmnd *cmd)
{
	u8 buf[32] = {};

	if(cmd->cmnd[0] == READ_CAPACITY)
	{
		u64 last = port->sectors - 1;

		put_unaligned_be32(last > 0xfffffffe ? 0xffffffff : last, &buf[0]);
		put_unaligned_be32(SATA_SECTOR, &buf[4]);
		sata_reply(cmd, buf, 8);
		return;
	}
	put_unaligned_be64(port->sectors - 1, &buf[0]);
	put_unaligned_be32(SATA_SECTOR, &buf[8]);
	sata_reply(cmd, buf, min_t(unsigned int, sizeof(buf), get_unaligned_be32(&cmd->cmnd[10])));
}

static void sata_rw(struct sata_port *port, struct scsi_cmnd *cmd)
{
	const u8 *cdb = cmd->cmnd;
	bool write;
	u64 lba;
	u32 count;
	struct scatterlist *sg;
	unsigned int done = 0;
	int i, err = 0;

	switch(cdb[0])
	{
		case READ_6:
		case WRITE_6:
			lba = get_unaligned_be24(&cdb[1]) & 0x1fffff;
			count = cdb[4] ?: 256;
			break;
		case READ_10:
		case WRITE_10:
			lba = get_unaligned_be32(&cdb[2]);
			count = get_unaligned_be16(&cdb[7]);
			break;
		default:
			lba = get_unaligned_be64(&cdb[2]);
			count = get_unaligned_be32(&cdb[10]);
			break;
	}
	write = cdb[0] == WRITE_6 || cdb[0] == WRITE_10 || cdb[0] == WRITE_16;

	if(lba + count > port->sectors || lba + count < lba)
	{
		sata_sense(cmd, ILLEGAL_REQUEST, 0x21, 0);
		return;
	}
	if(write && port->ro)
	{
		sata_sense(cmd, DATA_PROTECT, 0x27, 0);
		return;
	}

	scsi_for_each_sg(cmd, sg, scsi_sg_count(cmd), i)
	{
		unsigned int sectors = sg->length / SATA_SECTOR;

		if(WARN_ON_ONCE(sg->length % SATA_SECTOR) || done + sectors > count)
		{
			err = 3;
			break;
		}
		err = sata_command(port, write ? ATA_WRITE_DMA_EXT : ATA_READ_DMA_EXT, lba + done, sectors, sg_phys(sg));
		if(err)
		{
			break;
		}
		done += sectors;
	}
	scsi_set_resid(cmd, scsi_bufflen(cmd) - done * SATA_SECTOR);
	if(err == SATA_ERR_MEDIA)
	{
		sata_sense(cmd, MEDIUM_ERROR, write ? 0x0c : 0x11, 0);
	}
	else if(err)
	{
		sata_sense(cmd, HARDWARE_ERROR, 0x44, 0);
	}
}

static int sata_queuecommand(struct Scsi_Host *shost, struct scsi_cmnd *cmd)
{
	struct sata_port *port = cmd->device->hostdata;
	unsigned long flags;

	cmd->result = SAM_STAT_GOOD;
	if(!port)
	{
		cmd->result = DID_BAD_TARGET << 16;
		scsi_done(cmd);
		return 0;
	}

	spin_lock_irqsave(&port->lock, flags);
	switch(cmd->cmnd[0])
	{
		case TEST_UNIT_READY:
		case START_STOP:
		case ALLOW_MEDIUM_REMOVAL:
		case VERIFY:
		case VERIFY_16:
			break;
		case INQUIRY:
			sata_inquiry(port, cmd);
			break;
		case REQUEST_SENSE:
		{
			u8 sense[18] = { 0x70, 0, NO_SENSE, 0, 0, 0, 0, 10 };
	
			sata_reply(cmd, sense, sizeof(sense));
			break;
		}
		case MODE_SENSE:
		case MODE_SENSE_10:
			sata_mode_sense(port, cmd);
			break;
		case READ_CAPACITY:
			sata_read_capacity(port, cmd);
			break;
		case SERVICE_ACTION_IN_16:
			if((cmd->cmnd[1] & 0x1f) == SAI_READ_CAPACITY_16)
			{
				sata_read_capacity(port, cmd);
			}
			else
			{
				sata_sense(cmd, ILLEGAL_REQUEST, 0x24, 0);
			}
			break;
		case READ_6:
		case READ_10:
		case READ_16:
		case WRITE_6:
		case WRITE_10:
		case WRITE_16:
			sata_rw(port, cmd);
			break;
		case SYNCHRONIZE_CACHE:
		case SYNCHRONIZE_CACHE_16:
			if(sata_command(port, ATA_FLUSH_CACHE_EXT, 0, 0, 0))
			{
				sata_sense(cmd, HARDWARE_ERROR, 0x44, 0);
			}
			break;
		default:
			sata_sense(cmd, ILLEGAL_REQUEST, 0x20, 0);
			break;
	}

	spin_unlock_irqrestore(&port->lock, flags);
	scsi_done(cmd);
	return 0;
}

/* only the ports with a disk become SCSI devices */
static int sata_sdev_init(struct scsi_device *sdev)
{
	if(sdev->channel || sdev->lun || sdev->id >= SATA_PORTS || !sata_ports[sdev->id])
	{
		return -ENXIO;
	}
	sdev->hostdata = sata_ports[sdev->id];
	return 0;
}

static const struct scsi_host_template sata_sht = {
	.module				= THIS_MODULE,
	.name				= "emex64-sata",
	.proc_name			= "emex64-sata",
	.queuecommand		= sata_queuecommand,
	.sdev_init			= sata_sdev_init,
	.can_queue			= 1,
	.cmd_per_lun		= 1,
	.this_id			= -1,
	.sg_tablesize		= 256,
	.max_sectors		= 65535,
	.skip_settle_delay	= 1,
};

static void sata_identify(struct sata_port *port)
{
	char *id = (char *)__get_free_page(GFP_KERNEL);
	char model[41];
	int i;

	strscpy(port->model, "emex64 disk", sizeof(port->model));
	if(!id)
	{
		return;
	}
	if(!sata_command(port, ATA_IDENTIFY, 0, 1, __pa(id)))
	{
		memcpy(model, id, 40);
		model[40] = 0;
		for(i = strlen(model) - 1; i >= 0 && model[i] == ' '; i--)
		{
			model[i] = 0;
		}
		strscpy(port->model, model, sizeof(port->model));
	}
	free_page((unsigned long)id);
}

static int sata_port_init(unsigned int p)
{
	unsigned long regs = sata_bar + SATA_PORT(p);
	unsigned long ssts = emex64_read(regs + PORT_SSTS);
	struct sata_port *port;

	port = kzalloc(sizeof(*port), GFP_KERNEL);
	if(!port)
	{
		return -ENOMEM;
	}
	port->regs = regs;
	spin_lock_init(&port->lock);
	port->slots = (struct sata_slot *)__get_free_page(GFP_KERNEL | __GFP_ZERO);
	if(!port->slots)
	{
		kfree(port);
		return -ENOMEM;
	}
	emex64_write(regs + PORT_IE, 0);
	emex64_write(regs + PORT_CLB, __pa(port->slots));
	emex64_write(regs + PORT_CMD, CMD_ST);
	port->sectors = emex64_read(regs + PORT_SECTORS);
	port->ro = ssts & SSTS_RO;
	sata_identify(port);
	pr_info("emex64-sata: port %u: %s, %llu MiB%s\n", p, port->model, (unsigned long long)port->sectors >> 11, port->ro ? ", read only" : "");
	sata_ports[p] = port;
	return 0;
}

static int __init sata_init(void)
{
	struct platform_device *pdev;
	struct Scsi_Host *shost;
	unsigned long cfg, pi;
	unsigned int irq, p, disks = 0;
	int ret;

	cfg = emex64_pci_find(EMEX64_PCI_VENDOR, SATA_DEVICE, &sata_bar, &irq);
	if(!cfg || !sata_bar)
	{
		return -ENODEV;
	}
	emex64_pci_enable(cfg, EMEX64_PCI_MEM | EMEX64_PCI_MASTER);

	emex64_write(sata_bar + SATA_GHC, GHC_RESET);
	pi = emex64_read(sata_bar + SATA_PI);
	for(p = 0; p < SATA_PORTS; p++)
	{
		if(!(pi & BIT(p)) || !(emex64_read(sata_bar + SATA_PORT(p) + PORT_SSTS) & SSTS_PRESENT))
		{
			continue;
		}
		if(!sata_port_init(p))
		{
			disks++;
		}
	}
	if(!disks)
	{
		return 0;
	}

	pdev = platform_device_register_simple("emex64-sata", -1, NULL, 0);
	if(IS_ERR(pdev))
	{
		return PTR_ERR(pdev);
	}
	dma_coerce_mask_and_coherent(&pdev->dev, DMA_BIT_MASK(64));

	shost = scsi_host_alloc(&sata_sht, 0);
	if(!shost)
	{
		return -ENOMEM;
	}
	shost->max_id = SATA_PORTS;
	shost->max_lun = 1;
	shost->max_channel = 0;
	ret = scsi_add_host(shost, &pdev->dev);
	if(ret)
	{
		scsi_host_put(shost);
		return ret;
	}
	scsi_scan_host(shost);
	return 0;
}

device_initcall(sata_init);
