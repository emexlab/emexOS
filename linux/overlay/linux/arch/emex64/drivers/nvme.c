/* SPDX-License-Identifier: GPL-2.0 */

#include <linux/blk-mq.h>
#include <linux/blkdev.h>
#include <linux/dma-mapping.h>
#include <linux/gfp.h>
#include <linux/init.h>
#include <linux/io.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/reboot.h>
#include <linux/spinlock.h>
#include <linux/device.h>
#include <linux/sysfs.h>
#include <asm/emex64.h>
#include <asm/setup.h>

#include "nvme.h"

#define E64_NVME_DEVICE			0x0006

#define E64_NVME_CAP			0x00
#define E64_NVME_VS				0x08
#define E64_NVME_INTMS			0x10
#define E64_NVME_INTMC			0x18
#define E64_NVME_CC				0x20
#define E64_NVME_CSTS			0x28
#define E64_NVME_AQA			0x30
#define E64_NVME_ASQ			0x38
#define E64_NVME_ACQ			0x40
#define E64_NVME_SQ_TAIL(q)		(0x1000 + (q) * 0x10)
#define E64_NVME_CQ_HEAD(q)		(0x1008 + (q) * 0x10)

#define E64_NVME_QUEUES			17
#define E64_NVME_DEPTH			64
#define E64_NVME_MAX_SECTORS	2048
#define E64_NVME_MAX_PRPS		256

struct emex64_nvme_dev;

struct emex64_nvme_queue {
	struct emex64_nvme_dev *dev;
	spinlock_t lock;
	struct nvme_command *sq;
	struct nvme_completion *cq;
	__le64 *prps;
	u16 qid;
	u16 sq_tail;
	u16 cq_head;
	u8 cq_phase;
	bool enabled;
};

struct emex64_nvme_iod {
	struct nvme_request req;
	struct nvme_command cmd;
};

struct emex64_nvme_dev {
	struct nvme_ctrl ctrl;
	unsigned long regs;
	struct blk_mq_tag_set admin_tagset;
	struct blk_mq_tag_set tagset;
	struct emex64_nvme_queue queues[E64_NVME_QUEUES];
	unsigned int io_queues;
	struct notifier_block reboot;
};

static inline struct emex64_nvme_dev *to_emex64_nvme(struct nvme_ctrl *ctrl)
{
	return container_of(ctrl, struct emex64_nvme_dev, ctrl);
}

static int emex64_nvme_reg(u32 off)
{
	switch(off)
	{
		case NVME_REG_CAP:
			return E64_NVME_CAP;
		case NVME_REG_VS:
			return E64_NVME_VS;
		case NVME_REG_INTMS:
			return E64_NVME_INTMS;
		case NVME_REG_INTMC:
			return E64_NVME_INTMC;
		case NVME_REG_CC:
			return E64_NVME_CC;
		case NVME_REG_CSTS:
			return E64_NVME_CSTS;
		case NVME_REG_AQA:
			return E64_NVME_AQA;
		case NVME_REG_ASQ:
			return E64_NVME_ASQ;
		case NVME_REG_ACQ:
			return E64_NVME_ACQ;
		default:
			return -1;
	}
}

static int emex64_nvme_reg_read32(struct nvme_ctrl *ctrl, u32 off, u32 *val)
{
	int reg = emex64_nvme_reg(off);
	*val = reg < 0 ? 0 : (u32)emex64_read(to_emex64_nvme(ctrl)->regs + reg);
	return 0;
}

static int emex64_nvme_reg_write32(struct nvme_ctrl *ctrl, u32 off, u32 val)
{
	int reg = emex64_nvme_reg(off);
	if(reg >= 0)
	{
		emex64_write(to_emex64_nvme(ctrl)->regs + reg, val);
	}
	return 0;
}

static int emex64_nvme_reg_read64(struct nvme_ctrl *ctrl, u32 off, u64 *val)
{
	int reg = emex64_nvme_reg(off);
	*val = reg < 0 ? 0 : emex64_read(to_emex64_nvme(ctrl)->regs + reg);
	return 0;
}

static bool emex64_nvme_run(struct emex64_nvme_queue *q, struct nvme_command *cmd, struct nvme_completion *cqe)
{
	unsigned long regs = q->dev->regs;

	memcpy(&q->sq[q->sq_tail], cmd, sizeof(*cmd));
	if(++q->sq_tail == E64_NVME_DEPTH)
	{
		q->sq_tail = 0;
	}
	mb();
	emex64_write(regs + E64_NVME_SQ_TAIL(q->qid), q->sq_tail);
	mb();

	for(;;)
	{
		memcpy(cqe, &q->cq[q->cq_head], sizeof(*cqe));
		if((le16_to_cpu(cqe->status) & 1) != q->cq_phase)
		{
			return false;
		}
		if(++q->cq_head == E64_NVME_DEPTH)
		{
			q->cq_head = 0;
			q->cq_phase ^= 1;
		}
		emex64_write(regs + E64_NVME_CQ_HEAD(q->qid), q->cq_head);
		if(unlikely(nvme_is_aen_req(q->qid, cqe->command_id)))
		{
			nvme_complete_async_event(&q->dev->ctrl, cqe->status, &cqe->result);
			continue;
		}
		return cqe->command_id == cmd->common.command_id;
	}
}

static blk_status_t emex64_nvme_add(struct emex64_nvme_queue *q, struct nvme_command *cmd, unsigned int *count, phys_addr_t phys, unsigned int len)
{
	while(len)
	{
		unsigned int piece = min_t(unsigned int, len, NVME_CTRL_PAGE_SIZE - (phys & (NVME_CTRL_PAGE_SIZE - 1)));
		if(*count == 0)
		{
			cmd->common.dptr.prp1 = cpu_to_le64(phys);
		}
		else
		{
			if(WARN_ON_ONCE(phys & (NVME_CTRL_PAGE_SIZE - 1)) || *count > E64_NVME_MAX_PRPS)
			{
				return BLK_STS_IOERR;
			}
			q->prps[*count - 1] = cpu_to_le64(phys);
		}
		(*count)++;
		phys += piece;
		len -= piece;
	}
	return BLK_STS_OK;
}

static blk_status_t emex64_nvme_map(struct emex64_nvme_queue *q, struct request *req, struct nvme_command *cmd)
{
	struct req_iterator iter;
	struct bio_vec bv;
	unsigned int count = 0;
	blk_status_t ret = BLK_STS_OK;

	if(req->rq_flags & RQF_SPECIAL_PAYLOAD)
	{
		bv = req->special_vec;
		ret = emex64_nvme_add(q, cmd, &count, page_to_phys(bv.bv_page) + bv.bv_offset, bv.bv_len);
	}
	else
	{
		rq_for_each_bvec(bv, req, iter)
		{
			ret = emex64_nvme_add(q, cmd, &count, page_to_phys(bv.bv_page) + bv.bv_offset, bv.bv_len);
			if(ret)
			{
				break;
			}
		}
	}
	if(ret)
	{
		return ret;
	}

	if(count == 2)
	{
		cmd->common.dptr.prp2 = q->prps[0];
	}
	else if(count > 2)
	{
		cmd->common.dptr.prp2 = cpu_to_le64(__pa(q->prps));
	}
	else
	{
		cmd->common.dptr.prp2 = 0;
	}
	return BLK_STS_OK;
}

static blk_status_t emex64_nvme_queue_rq(struct blk_mq_hw_ctx *hctx, const struct blk_mq_queue_data *bd)
{
	struct nvme_ns *ns = hctx->queue->queuedata;
	struct emex64_nvme_queue *q = hctx->driver_data;
	struct emex64_nvme_dev *dev = q->dev;
	struct request *req = bd->rq;
	struct emex64_nvme_iod *iod = blk_mq_rq_to_pdu(req);
	struct nvme_command *cmd = &iod->cmd;
	struct nvme_completion cqe;
	unsigned long flags;
	blk_status_t ret;

	if(unlikely(!q->enabled))
	{
		return BLK_STS_IOERR;
	}
	if(!nvme_check_ready(&dev->ctrl, req, true))
	{
		return nvme_fail_nonready_command(&dev->ctrl, req);
	}

	ret = nvme_setup_cmd(ns, req);
	if(ret)
	{
		return ret;
	}

	spin_lock_irqsave(&q->lock, flags);
	if(blk_rq_nr_phys_segments(req))
	{
		ret = emex64_nvme_map(q, req, cmd);
		if(ret)
		{
			spin_unlock_irqrestore(&q->lock, flags);
			nvme_cleanup_cmd(req);
			return ret;
		}
	}
	nvme_start_request(req);
	if(!emex64_nvme_run(q, cmd, &cqe))
	{
		cqe.status = cpu_to_le16(NVME_SC_INTERNAL << 1);
		cqe.result.u64 = 0;
	}
	spin_unlock_irqrestore(&q->lock, flags);

	if(!nvme_try_complete_req(req, cqe.status, cqe.result))
	{
		nvme_complete_rq(req);
	}
	return BLK_STS_OK;
}

static int emex64_nvme_init_request(struct blk_mq_tag_set *set, struct request *req, unsigned int hctx_idx, unsigned int numa_node)
{
	struct emex64_nvme_iod *iod = blk_mq_rq_to_pdu(req);

	nvme_req(req)->ctrl = set->driver_data;
	nvme_req(req)->cmd = &iod->cmd;
	return 0;
}

static int emex64_nvme_admin_init_hctx(struct blk_mq_hw_ctx *hctx, void *data, unsigned int hctx_idx)
{
	hctx->driver_data = &to_emex64_nvme(data)->queues[0];
	return 0;
}

static int emex64_nvme_init_hctx(struct blk_mq_hw_ctx *hctx, void *data, unsigned int hctx_idx)
{
	hctx->driver_data = &to_emex64_nvme(data)->queues[hctx_idx + 1];
	return 0;
}

static const struct blk_mq_ops emex64_nvme_admin_mq_ops = {
	.queue_rq		= emex64_nvme_queue_rq,
	.complete		= nvme_complete_rq,
	.init_hctx		= emex64_nvme_admin_init_hctx,
	.init_request	= emex64_nvme_init_request,
};

static const struct blk_mq_ops emex64_nvme_mq_ops = {
	.queue_rq		= emex64_nvme_queue_rq,
	.complete		= nvme_complete_rq,
	.init_hctx		= emex64_nvme_init_hctx,
	.init_request	= emex64_nvme_init_request,
};

static void emex64_nvme_submit_async_event(struct nvme_ctrl *ctrl)
{
	struct emex64_nvme_queue *q = &to_emex64_nvme(ctrl)->queues[0];
	struct nvme_command c = { };
	struct nvme_completion cqe;
	unsigned long flags;

	c.common.opcode = nvme_admin_async_event;
	c.common.command_id = NVME_AQ_BLK_MQ_DEPTH;

	spin_lock_irqsave(&q->lock, flags);
	if(q->enabled)
	{
		emex64_nvme_run(q, &c, &cqe);
	}
	spin_unlock_irqrestore(&q->lock, flags);
}

static void emex64_nvme_free_ctrl(struct nvme_ctrl *ctrl)
{
	kfree(to_emex64_nvme(ctrl));
}

static int emex64_nvme_get_address(struct nvme_ctrl *ctrl, char *buf, int size)
{
	return snprintf(buf, size, "emex64-nvme\n");
}

static ssize_t storage_role_show(struct device *dev,
                                 struct device_attribute *attr,
                                 char *buf)
{
	return sysfs_emit(buf, "nand\n");
}

static DEVICE_ATTR_RO(storage_role);

static const struct nvme_ctrl_ops emex64_nvme_ctrl_ops = {
	.name				= "emex64",
	.module				= THIS_MODULE,
	.reg_read32			= emex64_nvme_reg_read32,
	.reg_write32		= emex64_nvme_reg_write32,
	.reg_read64			= emex64_nvme_reg_read64,
	.free_ctrl			= emex64_nvme_free_ctrl,
	.submit_async_event	= emex64_nvme_submit_async_event,
	.get_address		= emex64_nvme_get_address,
	.get_virt_boundary	= nvme_get_virt_boundary,
};

static int emex64_nvme_queue_init(struct emex64_nvme_dev *dev, unsigned int qid)
{
	struct emex64_nvme_queue *q = &dev->queues[qid];

	BUILD_BUG_ON(E64_NVME_DEPTH * sizeof(struct nvme_command) > PAGE_SIZE);
	BUILD_BUG_ON(E64_NVME_MAX_PRPS * sizeof(__le64) > PAGE_SIZE);
	if(!q->sq)
	{
		q->dev = dev;
		q->qid = qid;
		spin_lock_init(&q->lock);
		q->sq = (void *)get_zeroed_page(GFP_KERNEL);
		q->cq = (void *)get_zeroed_page(GFP_KERNEL);
		q->prps = (void *)get_zeroed_page(GFP_KERNEL);
		if(!q->sq || !q->cq || !q->prps)
		{
			return -ENOMEM;
		}
	}

	memset(q->cq, 0, PAGE_SIZE);
	q->sq_tail = 0;
	q->cq_head = 0;
	q->cq_phase = 1;
	return 0;
}

static int emex64_nvme_enable(struct emex64_nvme_dev *dev)
{
	struct emex64_nvme_queue *q = &dev->queues[0];
	unsigned int i;
	int ret;

	for(i = 0; i < E64_NVME_QUEUES; i++)
	{
		dev->queues[i].enabled = false;
	}
	ret = emex64_nvme_queue_init(dev, 0);
	if(ret)
	{
		return ret;
	}

	dev->ctrl.cap = emex64_read(dev->regs + E64_NVME_CAP);
	ret = nvme_disable_ctrl(&dev->ctrl, false);
	if(ret)
	{
		return ret;
	}
	emex64_write(dev->regs + E64_NVME_INTMS, ~0UL);
	emex64_write(dev->regs + E64_NVME_AQA, (E64_NVME_DEPTH - 1) | ((E64_NVME_DEPTH - 1) << 16));
	emex64_write(dev->regs + E64_NVME_ASQ, __pa(q->sq));
	emex64_write(dev->regs + E64_NVME_ACQ, __pa(q->cq));
	ret = nvme_enable_ctrl(&dev->ctrl);
	if(ret)
	{
		return ret;
	}
	q->enabled = true;
	return 0;
}

static int emex64_nvme_setup_io_queues(struct emex64_nvme_dev *dev)
{
	int count = min_t(int, num_possible_cpus(), E64_NVME_QUEUES - 1);
	unsigned int qid;
	int ret;

	ret = nvme_set_queue_count(&dev->ctrl, &count);
	if(ret < 0)
	{
		return ret;
	}
	if(count < 1)
	{
		return -EIO;
	}
	count = min_t(int, count, E64_NVME_QUEUES - 1);

	for(qid = 1; qid <= count; qid++)
	{
		struct emex64_nvme_queue *q = &dev->queues[qid];
		struct nvme_command c = { };

		ret = emex64_nvme_queue_init(dev, qid);
		if(ret)
		{
			return ret;
		}

		c.create_cq.opcode = nvme_admin_create_cq;
		c.create_cq.prp1 = cpu_to_le64(__pa(q->cq));
		c.create_cq.cqid = cpu_to_le16(qid);
		c.create_cq.qsize = cpu_to_le16(E64_NVME_DEPTH - 1);
		c.create_cq.cq_flags = cpu_to_le16(NVME_QUEUE_PHYS_CONTIG);
		ret = nvme_submit_sync_cmd(dev->ctrl.admin_q, &c, NULL, 0);
		if(ret)
		{
			return ret < 0 ? ret : -EIO;
		}

		memset(&c, 0, sizeof(c));
		c.create_sq.opcode = nvme_admin_create_sq;
		c.create_sq.prp1 = cpu_to_le64(__pa(q->sq));
		c.create_sq.sqid = cpu_to_le16(qid);
		c.create_sq.qsize = cpu_to_le16(E64_NVME_DEPTH - 1);
		c.create_sq.sq_flags = cpu_to_le16(NVME_QUEUE_PHYS_CONTIG | NVME_SQ_PRIO_MEDIUM);
		c.create_sq.cqid = cpu_to_le16(qid);
		ret = nvme_submit_sync_cmd(dev->ctrl.admin_q, &c, NULL, 0);
		if(ret)
		{
			return ret < 0 ? ret : -EIO;
		}
		q->enabled = true;
	}
	dev->io_queues = count;
	dev->ctrl.queue_count = count + 1;
	return 0;
}

static void emex64_nvme_reset_work(struct work_struct *work)
{
	struct emex64_nvme_dev *dev = container_of(work, struct emex64_nvme_dev, ctrl.reset_work);
	int ret = -ENODEV;

	if(nvme_ctrl_state(&dev->ctrl) != NVME_CTRL_RESETTING)
	{
		return;
	}

	nvme_quiesce_io_queues(&dev->ctrl);
	nvme_quiesce_admin_queue(&dev->ctrl);
	ret = emex64_nvme_enable(dev);
	nvme_unquiesce_admin_queue(&dev->ctrl);
	if(ret || !nvme_change_ctrl_state(&dev->ctrl, NVME_CTRL_CONNECTING))
	{
		goto failed;
	}
	ret = nvme_init_ctrl_finish(&dev->ctrl, false);
	if(ret)
	{
		goto failed;
	}
	ret = emex64_nvme_setup_io_queues(dev);
	if(ret)
	{
		goto failed;
	}
	nvme_unquiesce_io_queues(&dev->ctrl);
	if(!nvme_change_ctrl_state(&dev->ctrl, NVME_CTRL_LIVE))
	{
		goto failed;
	}
	nvme_start_ctrl(&dev->ctrl);
	return;

failed:
	nvme_unquiesce_io_queues(&dev->ctrl);
	dev_err(dev->ctrl.device, "the reset of the controller failed (%d)\n", ret);
}

static int emex64_nvme_reboot(struct notifier_block *nb, unsigned long action, void *data)
{
	struct emex64_nvme_dev *dev = container_of(nb, struct emex64_nvme_dev, reboot);

	nvme_disable_ctrl(&dev->ctrl, true);
	return NOTIFY_DONE;
}

static int __init emex64_nvme_init(void)
{
	struct platform_device *pdev;
	struct emex64_nvme_dev *dev;
	unsigned long cfg, bar;
	unsigned int irq;
	int ret;

	cfg = emex64_pci_find(EMEX64_PCI_VENDOR, E64_NVME_DEVICE, &bar, &irq);
	if(!cfg || !bar)
	{
		return -ENODEV;
	}
	emex64_pci_enable(cfg, EMEX64_PCI_MEM | EMEX64_PCI_MASTER);

	pdev = platform_device_register_simple("emex64-nvme", -1, NULL, 0);
	if(IS_ERR(pdev))
	{
		return PTR_ERR(pdev);
	}
	dma_coerce_mask_and_coherent(&pdev->dev, DMA_BIT_MASK(64));

	dev = kzalloc(sizeof(*dev), GFP_KERNEL);
	if(!dev)
	{
		return -ENOMEM;
	}
	dev->regs = bar;
	INIT_WORK(&dev->ctrl.reset_work, emex64_nvme_reset_work);
	dev->ctrl.sqsize = E64_NVME_DEPTH - 1;
	dev->ctrl.max_hw_sectors = E64_NVME_MAX_SECTORS;
	dev->ctrl.max_segments = E64_NVME_MAX_PRPS / 2;

	ret = nvme_init_ctrl(&dev->ctrl, &pdev->dev, &emex64_nvme_ctrl_ops, 0);
	if(ret)
	{
		kfree(dev);
		return ret;
	}
	ret = nvme_add_ctrl(&dev->ctrl);
	if(ret)
	{
		goto put_ctrl;
	}

	ret = device_create_file(dev->ctrl.device, &dev_attr_storage_role);
	if(ret)
	{
		goto uninit_ctrl;
	}

	ret = emex64_nvme_enable(dev);
	if(ret)
	{
		goto uninit_ctrl;
	}
	ret = nvme_alloc_admin_tag_set(&dev->ctrl, &dev->admin_tagset, &emex64_nvme_admin_mq_ops, sizeof(struct emex64_nvme_iod));
	if(ret)
	{
		goto uninit_ctrl;
	}
	if(!nvme_change_ctrl_state(&dev->ctrl, NVME_CTRL_CONNECTING))
	{
		ret = -EBUSY;
		goto uninit_ctrl;
	}
	ret = nvme_init_ctrl_finish(&dev->ctrl, false);
	if(ret)
	{
		goto uninit_ctrl;
	}
	ret = emex64_nvme_setup_io_queues(dev);
	if(ret)
	{
		goto uninit_ctrl;
	}
	ret = nvme_alloc_io_tag_set(&dev->ctrl, &dev->tagset, &emex64_nvme_mq_ops, 1, sizeof(struct emex64_nvme_iod));
	if(ret)
	{
		goto uninit_ctrl;
	}
	if(!nvme_change_ctrl_state(&dev->ctrl, NVME_CTRL_LIVE))
	{
		ret = -ENODEV;
		goto uninit_ctrl;
	}

	dev->reboot.notifier_call = emex64_nvme_reboot;
	register_reboot_notifier(&dev->reboot);

	pr_info("emex64-nvme: NAND storage controller, NVMe %u.%u, %u I/O queues\n", NVME_MAJOR(dev->ctrl.vs), NVME_MINOR(dev->ctrl.vs), dev->io_queues);
	nvme_start_ctrl(&dev->ctrl);
	nvme_put_ctrl(&dev->ctrl);
	return 0;

uninit_ctrl:
	pr_err("emex64-nvme: the NAND storage controller could not be set up (%d)\n", ret);
	nvme_uninit_ctrl(&dev->ctrl);
put_ctrl:
	nvme_put_ctrl(&dev->ctrl);
	return ret;
}

late_initcall(emex64_nvme_init);
