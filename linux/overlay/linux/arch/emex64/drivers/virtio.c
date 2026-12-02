/* SPDX-License-Identifier: GPL-2.0 */

#include <linux/device.h>
#include <linux/init.h>
#include <linux/interrupt.h>
#include <linux/list.h>
#include <linux/platform_device.h>
#include <linux/slab.h>
#include <linux/virtio.h>
#include <linux/virtio_config.h>
#include <linux/virtio_ring.h>
#include <asm/emex64.h>
#include <asm/setup.h>

#define E64V_PCI_DEVICE		0x1af4

#define REG_MAGIC			0x00
#define REG_DEVICE			0x08
#define REG_DEVICE_FEATURES	0x10
#define REG_DRIVER_FEATURES	0x18
#define REG_QUEUE_SEL		0x20
#define REG_QUEUE_NUM_MAX	0x28
#define REG_QUEUE_NUM		0x30
#define REG_QUEUE_READY		0x38
#define REG_QUEUE_NOTIFY	0x40
#define REG_INT_STATUS		0x48
#define REG_INT_ACK			0x50
#define REG_STATUS			0x58
#define REG_QUEUE_DESC		0x60
#define REG_QUEUE_DRIVER	0x68
#define REG_QUEUE_DEVICE	0x70
#define REG_CONFIG_GEN		0x78
#define REG_CONFIG			0x100

#define E64V_MAGIC			0x74726976UL
#define E64V_VERSION		2
#define INT_VRING			1
#define INT_CONFIG			2

struct e64_virtio {
	struct virtio_device vdev;
	struct platform_device *pdev;
	unsigned long base;
	unsigned int irq;
};

#define to_e64v(v)	container_of(v, struct e64_virtio, vdev)

static u64 e64v_get_features(struct virtio_device *vdev)
{
	return emex64_read(to_e64v(vdev)->base + REG_DEVICE_FEATURES);
}

static int e64v_finalize_features(struct virtio_device *vdev)
{
	struct e64_virtio *e = to_e64v(vdev);

	vring_transport_features(vdev);

	if(!__virtio_test_bit(vdev, VIRTIO_F_VERSION_1))
	{
		dev_err(&vdev->dev, "a device without VIRTIO_F_VERSION_1\n");
		return -EINVAL;
	}

	emex64_write(e->base + REG_DRIVER_FEATURES, vdev->features);
	return 0;
}

static void e64v_get(struct virtio_device *vdev, unsigned int offset, void *buf, unsigned int len)
{
	struct e64_virtio *e = to_e64v(vdev);
	unsigned long at = ~0UL, word = 0;
	u8 *p = buf;
	unsigned int i;

	for(i = 0; i < len; i++)
	{
		unsigned long reg = REG_CONFIG + ((offset + i) & ~7U);
		if(reg != at)
		{
			at = reg;
			word = emex64_read(e->base + reg);
		}
		p[i] = word >> (8 * ((offset + i) & 7));
	}
}

static void e64v_set(struct virtio_device *vdev, unsigned int offset, const void *buf, unsigned int len)
{
	struct e64_virtio *e = to_e64v(vdev);
	const u8 *p = buf;
	unsigned int i;

	for(i = 0; i < len; i++)
	{
		unsigned long reg = REG_CONFIG + ((offset + i) & ~7U);
		unsigned int shift = 8 * ((offset + i) & 7);
		unsigned long word = emex64_read(e->base + reg);

		word = (word & ~(0xffUL << shift)) | ((unsigned long)p[i] << shift);
		emex64_write(e->base + reg, word);
	}
}

static u32 e64v_generation(struct virtio_device *vdev)
{
	return emex64_read(to_e64v(vdev)->base + REG_CONFIG_GEN);
}

static u8 e64v_get_status(struct virtio_device *vdev)
{
	return emex64_read(to_e64v(vdev)->base + REG_STATUS) & 0xff;
}

static void e64v_set_status(struct virtio_device *vdev, u8 status)
{
	BUG_ON(status == 0);
	emex64_write(to_e64v(vdev)->base + REG_STATUS, status);
}

static void e64v_reset(struct virtio_device *vdev)
{
	emex64_write(to_e64v(vdev)->base + REG_STATUS, 0);
}

static bool e64v_notify(struct virtqueue *vq)
{
	emex64_write(to_e64v(vq->vdev)->base + REG_QUEUE_NOTIFY, vq->index);
	return true;
}

static irqreturn_t e64v_interrupt(int irq, void *opaque)
{
	struct e64_virtio *e = opaque;
	struct virtqueue *vq;
	unsigned long status;

	status = emex64_read(e->base + REG_INT_STATUS);
	if(!status)
	{
		return IRQ_NONE;
	}
	emex64_write(e->base + REG_INT_ACK, status);

	if(unlikely(status & INT_CONFIG))
	{
		virtio_config_changed(&e->vdev);
	}
	if(likely(status & INT_VRING))
	{
		virtio_device_for_each_vq(&e->vdev, vq)
		vring_interrupt(irq, vq);
	}

	return IRQ_HANDLED;
}

static void e64v_del_vq(struct virtqueue *vq)
{
	struct e64_virtio *e = to_e64v(vq->vdev);

	emex64_write(e->base + REG_QUEUE_SEL, vq->index);
	emex64_write(e->base + REG_QUEUE_READY, 0);
	vring_del_virtqueue(vq);
}

static void e64v_del_vqs(struct virtio_device *vdev)
{
	struct e64_virtio *e = to_e64v(vdev);
	struct virtqueue *vq, *n;

	list_for_each_entry_safe(vq, n, &vdev->vqs, list)
	e64v_del_vq(vq);

	free_irq(e->irq, e);
}

static void e64v_synchronize_cbs(struct virtio_device *vdev)
{
	synchronize_irq(to_e64v(vdev)->irq);
}

static struct virtqueue *e64v_setup_vq(struct virtio_device *vdev, unsigned int index, void (*callback)(struct virtqueue *vq), const char *name, bool ctx)
{
	struct e64_virtio *e = to_e64v(vdev);
	struct virtqueue *vq;
	unsigned int num;

	emex64_write(e->base + REG_QUEUE_SEL, index);
	if(emex64_read(e->base + REG_QUEUE_READY))
	{
		return ERR_PTR(-ENOENT);
	}

	num = emex64_read(e->base + REG_QUEUE_NUM_MAX);
	if(num == 0)
	{
		return ERR_PTR(-ENOENT);
	}

	vq = vring_create_virtqueue(index, num, PAGE_SIZE, vdev, true, true, ctx, e64v_notify, callback, name);
	if(!vq)
	{
		return ERR_PTR(-ENOMEM);
	}

	vq->num_max = num;

	emex64_write(e->base + REG_QUEUE_NUM, virtqueue_get_vring_size(vq));
	emex64_write(e->base + REG_QUEUE_DESC, virtqueue_get_desc_addr(vq));
	emex64_write(e->base + REG_QUEUE_DRIVER, virtqueue_get_avail_addr(vq));
	emex64_write(e->base + REG_QUEUE_DEVICE, virtqueue_get_used_addr(vq));
	emex64_write(e->base + REG_QUEUE_READY, 1);

	return vq;
}

static int e64v_find_vqs(struct virtio_device *vdev, unsigned int nvqs, struct virtqueue *vqs[], struct virtqueue_info vqs_info[], struct irq_affinity *desc)
{
	struct e64_virtio *e = to_e64v(vdev);
	int i, err, queue_idx = 0;

	err = request_irq(e->irq, e64v_interrupt, IRQF_SHARED, dev_name(&vdev->dev), e);
	if(err)
	{
		return err;
	}

	for(i = 0; i < nvqs; ++i)
	{
		struct virtqueue_info *vqi = &vqs_info[i];

		if(!vqi->name)
		{
			vqs[i] = NULL;
			continue;
		}

		vqs[i] = e64v_setup_vq(vdev, queue_idx++, vqi->callback, vqi->name, vqi->ctx);
		if(IS_ERR(vqs[i]))
		{
			e64v_del_vqs(vdev);
			return PTR_ERR(vqs[i]);
		}
	}

	return 0;
}

static const char *e64v_bus_name(struct virtio_device *vdev)
{
	return to_e64v(vdev)->pdev->name;
}

static const struct virtio_config_ops e64v_config_ops = {
	.get				= e64v_get,
	.set				= e64v_set,
	.generation			= e64v_generation,
	.get_status			= e64v_get_status,
	.set_status			= e64v_set_status,
	.reset				= e64v_reset,
	.find_vqs			= e64v_find_vqs,
	.del_vqs			= e64v_del_vqs,
	.get_features		= e64v_get_features,
	.finalize_features	= e64v_finalize_features,
	.bus_name			= e64v_bus_name,
	.synchronize_cbs	= e64v_synchronize_cbs,
};

static void e64v_release(struct device *dev)
{
	kfree(to_e64v(container_of(dev, struct virtio_device, dev)));
}

static int __init e64v_init(void)
{
	unsigned int slot, vendor, device, found = 0;

	for(slot = 0; slot < 32; slot++)
	{
		unsigned long cfg = emex64_pci_slot(slot, &vendor, &device);
		unsigned long bar, magic, id;
		struct platform_device *pdev;
		struct e64_virtio *e;
		unsigned int irq;
		int rc;

		if(!cfg || vendor != EMEX64_PCI_VENDOR || device != E64V_PCI_DEVICE)
		{
			continue;
		}

		emex64_pci_resources(cfg, &bar, &irq);
		if(!bar)
		{
			continue;
		}
		emex64_pci_enable(cfg, EMEX64_PCI_MEM | EMEX64_PCI_MASTER | EMEX64_PCI_IRQ);

		magic = emex64_read(bar + REG_MAGIC);
		if((magic & 0xffffffff) != E64V_MAGIC || (magic >> 32) != E64V_VERSION)
		{
			pr_warn("emex64-virtio: slot %u is no virtio device (%#lx)\n", slot, magic);
			continue;
		}
		id = emex64_read(bar + REG_DEVICE);
		if((id & 0xffffffff) == 0)
		{
			continue;
		}

		pdev = platform_device_register_simple("emex64-virtio", slot, NULL, 0);
		if(IS_ERR(pdev))
		{
			continue;
		}
		e = kzalloc(sizeof(*e), GFP_KERNEL);
		if(!e)
		{
			platform_device_unregister(pdev);
			return -ENOMEM;
		}
		e->pdev = pdev;
		e->base = bar;
		e->irq = irq;
		e->vdev.dev.parent = &pdev->dev;
		e->vdev.dev.release = e64v_release;
		e->vdev.config = &e64v_config_ops;
		e->vdev.id.device = id & 0xffffffff;
		e->vdev.id.vendor = id >> 32;

		rc = register_virtio_device(&e->vdev);
		if(rc)
		{
			put_device(&e->vdev.dev);
			continue;
		}
		found++;
	}

	if(found)
	{
		pr_info("emex64-virtio: %u device%s\n", found, found == 1 ? "" : "s");
	}

	return 0;
}

device_initcall(e64v_init);
