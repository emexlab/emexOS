/* SPDX-License-Identifier: GPL-2.0 */

#include <linux/dma-mapping.h>
#include <linux/init.h>
#include <linux/jiffies.h>
#include <linux/list.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/scatterlist.h>
#include <linux/slab.h>
#include <linux/spinlock.h>
#include <linux/usb.h>
#include <linux/usb/hcd.h>
#include <linux/workqueue.h>
#include <asm/emex64.h>
#include <asm/setup.h>

#define USB_DEVICE_ID			0x0002

#define REG_CAP					0x00
#define REG_CMD					0x08
#define REG_STS					0x10
#define REG_TDLIST				0x18
#define REG_DOORBELL			0x20
#define REG_ERROR				0x28
#define REG_PORT(p)				(0x100 + (p) * 0x20)
#define PORTSC					0x00
#define PORTCTL					0x08

#define CMD_RUN					(1 << 0)
#define CMD_RESET				(1 << 1)

#define PORTSC_CONNECTED		(1 << 0)
#define PORTSC_ENABLED			(1 << 1)
#define PORTSC_CHANGE			(1 << 2)
#define PORTSC_SPEED(sc)		(((sc) >> 8) & 0xf)
#define PORTCTL_RESET			(1 << 0)
#define PORTCTL_DISABLE			(1 << 1)
#define PORTCTL_CLEAR_CHANGE	(1 << 2)

#define SPEED_LOW				1
#define SPEED_FULL				2

#define TD_CONTROL				1
#define TD_BULK_IN				2
#define TD_BULK_OUT				3
#define TD_DONE					(1 << 0)
#define TD_ERROR				(1 << 1)
#define TD_MAX_LENGTH			(16 << 20)

/* completion codes */
#define ERR_STALL				1
#define ERR_NO_RESPONSE			2
#define ERR_BAD_TD				3
#define ERR_DMA					4
#define ERR_BABBLE				5
#define ERR_NAK					6

#define USB_PORTS				8
#define USB_TDS					32

struct e64usb_td {
	u64 type;
	u64 target;
	u64 setup;
	u64 buffer;
	u64 length;
	u64 status;
	u64 actual;
	u64 pad;
};

struct e64usb {
	unsigned long bar;
	spinlock_t lock;
	struct e64usb_td *tds;
	dma_addr_t tds_dma;
	struct list_head queue;
	struct workqueue_struct *wq;
	struct delayed_work work;
	u32 port_status[USB_PORTS];
};

struct e64usb_urb {
	struct list_head node;
	struct urb *urb;
};

static inline struct e64usb *hcd_to_e64usb(struct usb_hcd *hcd)
{
	return (struct e64usb *)hcd->hcd_priv;
}

static inline struct usb_hcd *e64usb_to_hcd(struct e64usb *e)
{
	return (struct usb_hcd *)((char *)e - offsetof(struct usb_hcd, hcd_priv));
}

static unsigned int e64usb_td(struct e64usb *e, unsigned int type, unsigned int address, unsigned int ep, const void *setup, dma_addr_t buf, u64 len, u64 *actual)
{
	struct e64usb_td *td = &e->tds[0];
	u64 status;

	td->type = type;
	td->target = (address & 0x7f) | ((u64)(ep & 0xf) << 8);
	td->setup = 0;
	if(setup)
	{
		memcpy(&td->setup, setup, 8);
	}
	td->buffer = buf;
	td->length = len;
	td->status = 0;
	td->actual = 0;
	mb();
	emex64_write(e->bar + REG_DOORBELL, 1);
	while(!(READ_ONCE(td->status) & TD_DONE))
	{
		cpu_relax();
	}
	mb();
	emex64_write(e->bar + REG_STS, ~0UL);
	status = td->status;
	*actual = td->actual;
	return (status & TD_ERROR) ? ((status >> 8) & 0xff) ?: ERR_BAD_TD : 0;
}

static int e64usb_errno(unsigned int code)
{
	switch(code)
	{
		case 0:
			return 0;
		case ERR_STALL:
			return -EPIPE;
		case ERR_NO_RESPONSE:
			return -EPROTO;
		case ERR_BABBLE:
			return -EOVERFLOW;
		case ERR_DMA:
			return -EIO;
		default:
			return -EINVAL;
	}
}

static int e64usb_run(struct e64usb *e, struct urb *urb)
{
	unsigned int address = usb_pipedevice(urb->pipe);
	unsigned int ep = usb_pipeendpoint(urb->pipe);
	bool in = usb_pipein(urb->pipe);
	unsigned int code;
	u64 actual;

	if(usb_pipecontrol(urb->pipe))
	{
		code = e64usb_td(e, TD_CONTROL, address, 0, urb->setup_packet, urb->transfer_buffer_length ? urb->transfer_dma : 0, urb->transfer_buffer_length, &actual);
		if(code == ERR_NAK)
		{
			return -EAGAIN;
		}
		urb->actual_length = actual;
		return e64usb_errno(code);
	}

	{
		unsigned int type = in ? TD_BULK_IN : TD_BULK_OUT;
		struct scatterlist *sg = urb->num_mapped_sgs ? urb->sg : NULL;
		unsigned int left_sgs = urb->num_mapped_sgs;
		dma_addr_t buf = sg ? sg_dma_address(sg) : urb->transfer_dma;
		u64 len = sg ? sg_dma_len(sg) : urb->transfer_buffer_length;
		u32 want = urb->transfer_buffer_length - urb->actual_length;

		if(urb->actual_length)
		{
			u32 skip = urb->actual_length;

			while(sg && skip >= len)
			{
				skip -= len;
				sg = sg_next(sg);
				left_sgs--;
				buf = sg_dma_address(sg);
				len = sg_dma_len(sg);
			}
			buf += skip;
			len -= skip;
		}

		for(;;)
		{
			u64 chunk = min_t(u64, min_t(u64, len, want), TD_MAX_LENGTH);

			code = e64usb_td(e, type, address, ep, NULL, buf, chunk, &actual);
			if(code == ERR_NAK)
			{
				return -EAGAIN;
			}
			urb->actual_length += actual;
			want -= actual;
			if(code)
			{
				return e64usb_errno(code);
			}
			if(actual < chunk || !want)
			{
				break;
			}
			buf += chunk;
			len -= chunk;
			if(!len)
			{
				if(!sg || --left_sgs == 0)
				{
					break;
				}
				sg = sg_next(sg);
				buf = sg_dma_address(sg);
				len = sg_dma_len(sg);
			}
		}
		if((urb->transfer_flags & URB_SHORT_NOT_OK) && in && urb->actual_length < urb->transfer_buffer_length)
		{
			return -EREMOTEIO;
		}
		return 0;
	}
}

static void e64usb_work(struct work_struct *work)
{
	struct e64usb *e = container_of(to_delayed_work(work), struct e64usb, work);
	struct usb_hcd *hcd = e64usb_to_hcd(e);
	struct e64usb_urb *q;
	struct urb *urb;
	unsigned long flags;
	int status;

	spin_lock_irqsave(&e->lock, flags);
	while((q = list_first_entry_or_null(&e->queue, struct e64usb_urb, node)))
	{
		urb = q->urb;
		status = e64usb_run(e, urb);
		if(status == -EAGAIN)
		{
			mod_delayed_work(e->wq, &e->work, msecs_to_jiffies(1) ?: 1);
			break;
		}
		list_del(&q->node);
		urb->hcpriv = NULL;
		kfree(q);
		usb_hcd_unlink_urb_from_ep(hcd, urb);
		spin_unlock_irqrestore(&e->lock, flags);
		usb_hcd_giveback_urb(hcd, urb, status);
		spin_lock_irqsave(&e->lock, flags);
	}

	spin_unlock_irqrestore(&e->lock, flags);
}

static int e64usb_urb_enqueue(struct usb_hcd *hcd, struct urb *urb, gfp_t mem_flags)
{
	struct e64usb *e = hcd_to_e64usb(hcd);
	struct e64usb_urb *q;
	unsigned long flags;
	int ret;

	if(!usb_pipecontrol(urb->pipe) && !usb_pipebulk(urb->pipe))
	{
		return -EINVAL;
	}

	q = kmalloc(sizeof(*q), mem_flags);
	if(!q)
	{
		return -ENOMEM;
	}
	q->urb = urb;

	spin_lock_irqsave(&e->lock, flags);
	ret = usb_hcd_link_urb_to_ep(hcd, urb);
	if(ret)
	{
		spin_unlock_irqrestore(&e->lock, flags);
		kfree(q);
		return ret;
	}
	urb->hcpriv = q;
	list_add_tail(&q->node, &e->queue);
	mod_delayed_work(e->wq, &e->work, 0);
	spin_unlock_irqrestore(&e->lock, flags);
	return 0;
}

static int e64usb_urb_dequeue(struct usb_hcd *hcd, struct urb *urb, int status)
{
	struct e64usb *e = hcd_to_e64usb(hcd);
	struct e64usb_urb *q;
	unsigned long flags;
	int ret;

	spin_lock_irqsave(&e->lock, flags);
	ret = usb_hcd_check_unlink_urb(hcd, urb, status);
	if(ret || !urb->hcpriv)
	{
		spin_unlock_irqrestore(&e->lock, flags);
		return ret;
	}
	q = urb->hcpriv;
	list_del(&q->node);
	urb->hcpriv = NULL;
	kfree(q);
	usb_hcd_unlink_urb_from_ep(hcd, urb);
	spin_unlock_irqrestore(&e->lock, flags);
	usb_hcd_giveback_urb(hcd, urb, status);
	return 0;
}

static void e64usb_endpoint_disable(struct usb_hcd *hcd, struct usb_host_endpoint *ep)
{
}

static int e64usb_get_frame_number(struct usb_hcd *hcd)
{
	return jiffies_to_msecs(jiffies) & 0x7ff;
}

static void e64usb_port_update(struct e64usb *e, unsigned int p)
{
	unsigned long sc = emex64_read(e->bar + REG_PORT(p) + PORTSC);

	u32 st = e->port_status[p];
	if(sc & PORTSC_CHANGE)
	{
		emex64_write(e->bar + REG_PORT(p) + PORTCTL, PORTCTL_CLEAR_CHANGE);
		st |= USB_PORT_STAT_C_CONNECTION << 16;
	}

	st &= ~(USB_PORT_STAT_CONNECTION | USB_PORT_STAT_ENABLE | USB_PORT_STAT_LOW_SPEED | USB_PORT_STAT_HIGH_SPEED);
	if(!(st & USB_PORT_STAT_POWER))
	{
		e->port_status[p] = st;
		return;
	}

	if(sc & PORTSC_CONNECTED)
	{
		st |= USB_PORT_STAT_CONNECTION;
		if(PORTSC_SPEED(sc) == SPEED_LOW)
		{
			st |= USB_PORT_STAT_LOW_SPEED;
		}
		else if(PORTSC_SPEED(sc) > SPEED_FULL)
		{
			st |= USB_PORT_STAT_HIGH_SPEED;
		}
	}

	if(sc & PORTSC_ENABLED)
	{
		st |= USB_PORT_STAT_ENABLE;
	}

	e->port_status[p] = st;
}

static int e64usb_hub_status_data(struct usb_hcd *hcd, char *buf)
{
	struct e64usb *e = hcd_to_e64usb(hcd);
	unsigned long flags;
	unsigned int p;
	bool changed = false;

	memset(buf, 0, DIV_ROUND_UP(USB_PORTS + 1, 8));
	spin_lock_irqsave(&e->lock, flags);
	for(p = 0; p < USB_PORTS; p++)
	{
		e64usb_port_update(e, p);
		if(e->port_status[p] >> 16)
		{
			buf[(p + 1) / 8] |= 1 << ((p + 1) % 8);
			changed = true;
		}
	}
	spin_unlock_irqrestore(&e->lock, flags);
	return changed ? DIV_ROUND_UP(USB_PORTS + 1, 8) : 0;
}

static void e64usb_hub_descriptor(struct usb_hub_descriptor *desc)
{
	int width = USB_PORTS / 8 + 1;

	memset(desc, 0, sizeof(*desc));
	desc->bDescriptorType = USB_DT_HUB;
	desc->bDescLength = USB_DT_HUB_NONVAR_SIZE + 2 * width;
	desc->bNbrPorts = USB_PORTS;
	desc->wHubCharacteristics = cpu_to_le16(HUB_CHAR_INDV_PORT_LPSM | HUB_CHAR_NO_OCPM);
	desc->bPwrOn2PwrGood = 1;
	memset(&desc->u.hs.DeviceRemovable[0], 0, width);
	memset(&desc->u.hs.DeviceRemovable[width], 0xff, width);
}

static int e64usb_hub_control(struct usb_hcd *hcd, u16 typeReq, u16 wValue, u16 wIndex, char *buf, u16 wLength)
{
	struct e64usb *e = hcd_to_e64usb(hcd);
	unsigned int p = wIndex - 1;
	unsigned long flags;
	int ret = 0;

	spin_lock_irqsave(&e->lock, flags);
	switch(typeReq)
	{
		case ClearHubFeature:
		case SetHubFeature:
			if(wValue != C_HUB_LOCAL_POWER && wValue != C_HUB_OVER_CURRENT)
			{
				ret = -EPIPE;
			}
			break;
		case GetHubDescriptor:
			e64usb_hub_descriptor((struct usb_hub_descriptor *)buf);
			break;
		case GetHubStatus:
			*(__le32 *)buf = 0;
			break;
		case GetPortStatus:
			if(p >= USB_PORTS)
			{
				ret = -EPIPE;
				break;
			}
			e64usb_port_update(e, p);
			((__le16 *)buf)[0] = cpu_to_le16(e->port_status[p]);
			((__le16 *)buf)[1] = cpu_to_le16(e->port_status[p] >> 16);
			break;
		case SetPortFeature:
			if(p >= USB_PORTS)
			{
				ret = -EPIPE;
				break;
			}
			switch(wValue)
			{
				case USB_PORT_FEAT_POWER:
					e->port_status[p] |= USB_PORT_STAT_POWER;
					break;
				case USB_PORT_FEAT_RESET:
					if(!(e->port_status[p] & USB_PORT_STAT_POWER))
					{
						break;
					}
					/* the bus reset is done when the write returns */
					emex64_write(e->bar + REG_PORT(p) + PORTCTL, PORTCTL_RESET);
					e64usb_port_update(e, p);
					e->port_status[p] |= USB_PORT_STAT_C_RESET << 16;
					break;
				case USB_PORT_FEAT_SUSPEND:
				case USB_PORT_FEAT_INDICATOR:
				case USB_PORT_FEAT_TEST:
					break;
				default:
					ret = -EPIPE;
			}
			break;
		case ClearPortFeature:
			if(p >= USB_PORTS)
			{
				ret = -EPIPE;
				break;
			}
			switch(wValue)
			{
				case USB_PORT_FEAT_ENABLE:
					emex64_write(e->bar + REG_PORT(p) + PORTCTL, PORTCTL_DISABLE);
					e64usb_port_update(e, p);
					break;
				case USB_PORT_FEAT_POWER:
					emex64_write(e->bar + REG_PORT(p) + PORTCTL, PORTCTL_DISABLE);
					e->port_status[p] &= ~USB_PORT_STAT_POWER;
					e64usb_port_update(e, p);
					break;
				case USB_PORT_FEAT_C_CONNECTION:
				case USB_PORT_FEAT_C_ENABLE:
				case USB_PORT_FEAT_C_SUSPEND:
				case USB_PORT_FEAT_C_OVER_CURRENT:
				case USB_PORT_FEAT_C_RESET:
					e->port_status[p] &= ~((1u << (wValue - 16)) << 16);
					break;
				case USB_PORT_FEAT_SUSPEND:
				case USB_PORT_FEAT_INDICATOR:
					break;
				default:
					ret = -EPIPE;
			}
			break;
		default:
			ret = -EPIPE;
	}

	spin_unlock_irqrestore(&e->lock, flags);
	return ret;
}

static int e64usb_start(struct usb_hcd *hcd)
{
	struct e64usb *e = hcd_to_e64usb(hcd);

	emex64_write(e->bar + REG_CMD, CMD_RESET);
	emex64_write(e->bar + REG_TDLIST, e->tds_dma);
	emex64_write(e->bar + REG_STS, ~0UL);
	emex64_write(e->bar + REG_CMD, CMD_RUN);

	hcd->state = HC_STATE_RUNNING;
	hcd->uses_new_polling = 1;
	set_bit(HCD_FLAG_POLL_RH, &hcd->flags);
	return 0;
}

static void e64usb_stop(struct usb_hcd *hcd)
{
	struct e64usb *e = hcd_to_e64usb(hcd);

	emex64_write(e->bar + REG_CMD, 0);
}

static const struct hc_driver e64usb_hc_driver = {
	.description		= "emex64-usb",
	.product_desc		= "emex64 USB host controller",
	.hcd_priv_size		= sizeof(struct e64usb),
	.flags				= HCD_USB2 | HCD_DMA | HCD_MEMORY,
	.start				= e64usb_start,
	.stop				= e64usb_stop,
	.urb_enqueue		= e64usb_urb_enqueue,
	.urb_dequeue		= e64usb_urb_dequeue,
	.endpoint_disable	= e64usb_endpoint_disable,
	.get_frame_number	= e64usb_get_frame_number,
	.hub_status_data	= e64usb_hub_status_data,
	.hub_control		= e64usb_hub_control,
};

static unsigned long e64usb_bar, e64usb_bar_phys;

static int e64usb_probe(struct platform_device *pdev)
{
	struct usb_hcd *hcd;
	struct e64usb *e;
	int ret;

	ret = dma_coerce_mask_and_coherent(&pdev->dev, DMA_BIT_MASK(64));
	if(ret)
	{
		return ret;
	}

	hcd = usb_create_hcd(&e64usb_hc_driver, &pdev->dev, dev_name(&pdev->dev));
	if(!hcd)
	{
		return -ENOMEM;
	}

	hcd->rsrc_start = e64usb_bar_phys;
	hcd->rsrc_len = 8192;
	hcd->self.sg_tablesize = ~0;

	e = hcd_to_e64usb(hcd);
	e->bar = e64usb_bar;
	spin_lock_init(&e->lock);
	INIT_LIST_HEAD(&e->queue);
	INIT_DELAYED_WORK(&e->work, e64usb_work);
	e->wq = alloc_ordered_workqueue("emex64-usb", WQ_HIGHPRI | WQ_MEM_RECLAIM);
	if(!e->wq)
	{
		ret = -ENOMEM;
		goto put_hcd;
	}
	e->tds = dma_alloc_coherent(&pdev->dev, USB_TDS * sizeof(struct e64usb_td), &e->tds_dma, GFP_KERNEL);
	if(!e->tds)
	{
		ret = -ENOMEM;
		goto free_wq;
	}

	ret = usb_add_hcd(hcd, 0, 0);
	if(ret)
	{
		goto free_tds;
	}
	platform_set_drvdata(pdev, hcd);
	return 0;

free_tds:
	dma_free_coherent(&pdev->dev, USB_TDS * sizeof(struct e64usb_td), e->tds, e->tds_dma);
free_wq:
	destroy_workqueue(e->wq);
put_hcd:
	usb_put_hcd(hcd);
	return ret;
}

static struct platform_driver e64usb_driver = {
	.probe	= e64usb_probe,
	.driver	= {
		.name					= "emex64-usb",
		.suppress_bind_attrs	= true,
	},
};

static int __init e64usb_init(void)
{
	struct platform_device *pdev;
	unsigned long cfg;
	unsigned int irq;
	int ret;

	if(usb_disabled())
	{
		return -ENODEV;
	}
	cfg = emex64_pci_find(EMEX64_PCI_VENDOR, USB_DEVICE_ID, &e64usb_bar, &irq);
	if(!cfg || !e64usb_bar)
	{
		return -ENODEV;
	}
	e64usb_bar_phys = emex64_pci_bar0(cfg);
	emex64_pci_enable(cfg, EMEX64_PCI_MEM | EMEX64_PCI_MASTER);

	ret = platform_driver_register(&e64usb_driver);
	if(ret)
	{
		return ret;
	}
	pdev = platform_device_register_simple("emex64-usb", -1, NULL, 0);
	if(IS_ERR(pdev))
	{
		platform_driver_unregister(&e64usb_driver);
		return PTR_ERR(pdev);
	}
	return 0;
}

device_initcall(e64usb_init);
