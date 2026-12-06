/* SPDX-License-Identifier: GPL-2.0 */

/* some random UDC driver =3 */

#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/io.h>
#include <linux/slab.h>
#include <linux/spinlock.h>
#include <linux/workqueue.h>
#include <linux/usb/gadget.h>
#include <linux/usb/ch9.h>
#include <asm/emex64.h>
#include <asm/io.h>

#define REG_CTRL 0x00
#define REG_IRQ 0x10
#define REG_MASK 0x18
#define REG_ADDR 0x20
#define REG_SETUP 0x28
#define RUN BIT(0)
#define RESET BIT(1)
#define BUS_RESET BIT(0)
#define SETUP BIT(1)
#define EP0_DONE BIT(2)
#define OUT_DONE BIT(3)
#define IN_DONE BIT(4)
#define START BIT(0)
#define DIR_IN BIT(1)
#define STALL BIT(2)
#define N_EP 5
#define BUF_SIZE (1024 * 1024)

struct eudc;

struct eep {
	struct usb_ep ep;
	struct eudc *udc;
	struct list_head queue;
	unsigned int number;
	bool in, enabled, active;
	void *bounce;
};

struct ereq {
	struct usb_request req;
	struct list_head node;
};

struct eudc {
	struct usb_gadget gadget;
	struct usb_gadget_driver *driver;
	void __iomem *regs;
	spinlock_t lock;
	struct delayed_work poll;
	struct eep ep[N_EP];
	bool running, setup_pending, resetting;
	u16 control_length;
};

static struct platform_device *pdev;

static const char * const names[] = {
	"ep0",
	"ep1out-bulk",
	"ep2in-bulk",
	"ep3out-bulk",
	"ep4in-bulk"
};

static inline struct eep *to_ep(struct usb_ep *ep)
{
	return container_of(ep, struct eep, ep);
}

static inline struct eudc *to_udc(struct usb_gadget *g)
{
	return container_of(g, struct eudc, gadget);
}

static unsigned int epreg(struct eep *ep)
{
	return ep->number ? 0x80 + ep->number * 0x20 : 0x30;
}

static u64 rd(struct eudc *u, unsigned int reg)
{
	return readq(u->regs + reg);
}

static void wr(struct eudc *u, unsigned int reg, u64 value)
{
	writeq(value, u->regs + reg);
}

static struct ereq *head(struct eep *ep)
{
	return list_first_entry_or_null(&ep->queue, struct ereq, node);
}

static void finish_req(struct eep *ep, struct ereq *r, int status)
{
	struct eudc *u = ep->udc;
	list_del_init(&r->node);
	r->req.status = status;
	spin_unlock(&u->lock);
	usb_gadget_giveback_request(&ep->ep, &r->req);
	spin_lock(&u->lock);
}

static void cancel_all(struct eep *ep, int status)
{
	struct ereq *r;
	wr(ep->udc, epreg(ep), 0);
	ep->active = false;
	while((r = head(ep)))
	{
		finish_req(ep, r, status);
	}
}

static void kick(struct eep *ep)
{
	struct eudc *u = ep->udc;
	struct ereq *r = head(ep);
	unsigned int n, reg = epreg(ep);
	if(!r || ep->active || !u->running || u->resetting || !ep->enabled || (!ep->number && !u->setup_pending))
	{
		return;
	}
 	n = r->req.length;
 	if(!ep->number)
	{
		n = min_t(unsigned int, n, u->control_length);
	}
 	if(ep->in && n)
	{
		memcpy(ep->bounce, r->req.buf, n);
	}
	wr(u, reg + 8, virt_to_phys(ep->bounce));
	wr(u, reg + 16, n);
	ep->active = true;
	wmb();
	wr(u, reg, START | (ep->in ? DIR_IN : 0));
}

static int enable_ep(struct usb_ep *usb, const struct usb_endpoint_descriptor *d)
{
	struct eep *ep = to_ep(usb);
	unsigned long flags;
	if(!ep->number || !d || !usb_endpoint_xfer_bulk(d) || usb_endpoint_num(d) != ep->number || !!usb_endpoint_dir_in(d) != ep->in || usb_endpoint_maxp(d) > 512)
	{
		return -EINVAL;
	}

	spin_lock_irqsave(&ep->udc->lock, flags);
	ep->enabled = true;
	usb->desc = d;
	usb->maxpacket = usb_endpoint_maxp(d);
	spin_unlock_irqrestore(&ep->udc->lock, flags);

	return 0;
}

static int disable_ep(struct usb_ep *usb)
{
	struct eep *ep = to_ep(usb);
	unsigned long flags;
	spin_lock_irqsave(&ep->udc->lock, flags);
	ep->enabled = false;
	cancel_all(ep, -ESHUTDOWN);
	usb->desc = NULL;
	spin_unlock_irqrestore(&ep->udc->lock, flags);
	return 0;
}

static struct usb_request *alloc_req(struct usb_ep *ep, gfp_t gfp)
{
	struct ereq *r = kzalloc(sizeof(*r), gfp);
	if(!r)
	{
		return NULL;
	}
	INIT_LIST_HEAD(&r->node);
	return &r->req;
}

static void free_req(struct usb_ep *ep, struct usb_request *req)
{
	kfree(container_of(req, struct ereq, req));
}

static int queue_req(struct usb_ep *usb, struct usb_request *req, gfp_t gfp)
{
	struct eep *ep = to_ep(usb);
	struct eudc *u = ep->udc;
	struct ereq *r = container_of(req, struct ereq, req);
	unsigned long flags;
	int ret = 0;
	if(req->length > BUF_SIZE || req->num_sgs || (req->length && !req->buf) || !req->complete)
	{
		return -EINVAL;
	}

	spin_lock_irqsave(&u->lock, flags);
	if(!u->running || u->resetting || !ep->enabled || (!ep->number && !u->setup_pending))
	{
		ret = -ESHUTDOWN;
	}
	else if(!list_empty(&r->node))
	{
		ret = -EBUSY;
	}
	else
	{
		req->actual = 0;
		req->status = -EINPROGRESS;
		list_add_tail(&r->node, &ep->queue);
		kick(ep);
	}

	spin_unlock_irqrestore(&u->lock, flags);
	return ret;
}

static int dequeue_req(struct usb_ep *usb, struct usb_request *req)
{
	struct eep *ep = to_ep(usb);
	struct eudc *u = ep->udc;
	struct ereq *r;
	unsigned long flags;
	int ret = -EINVAL;

	spin_lock_irqsave(&u->lock, flags);
	list_for_each_entry(r, &ep->queue, node)
	if(&r->req == req)
	{
  		if(r == head(ep) && ep->active)
		{
			wr(u, epreg(ep), 0);
			ep->active = false;
		}

		finish_req(ep, r, -ECONNRESET);
		kick(ep);
		ret = 0;
		break;
	}

	spin_unlock_irqrestore(&u->lock, flags); return ret;
}

static int halt_ep(struct usb_ep *usb, int value)
{
	struct eep *ep = to_ep(usb);
	unsigned long flags;
	if(ep->number || !value)
	{
		return -EOPNOTSUPP;
	}

	spin_lock_irqsave(&ep->udc->lock, flags);
	ep->udc->setup_pending = false; cancel_all(ep, -EPIPE);
	wr(ep->udc, epreg(ep), STALL);
	spin_unlock_irqrestore(&ep->udc->lock, flags);

	return 0;
}

static const struct usb_ep_ops ep_ops = {
	.enable = enable_ep,
	.disable = disable_ep,
	.alloc_request = alloc_req,
	.free_request = free_req,
	.queue = queue_req,
	.dequeue = dequeue_req,
	.set_halt = halt_ep,
};

static void control_reply(struct eudc *u, const void *buf, unsigned int len)
{
	struct eep *ep = &u->ep[0];
	if(len)
	{
		memcpy(ep->bounce, buf, len);
	}
	wr(u, 0x38, virt_to_phys(ep->bounce)); wr(u, 0x40, len); wmb();
	wr(u, 0x30, START | DIR_IN); u->setup_pending = false;
}

static void handle_setup(struct eudc *u)
{
	struct usb_ctrlrequest s;
	__le64 raw = cpu_to_le64(rd(u, REG_SETUP));
	int ret;
	struct eep *ep = &u->ep[0];
	struct usb_gadget_driver *driver = u->driver;
	memcpy(&s, &raw, sizeof(s));
	u->setup_pending = false;
	cancel_all(ep, -ECONNRESET);
	u->control_length = le16_to_cpu(s.wLength);
	ep->in = !!(s.bRequestType & USB_DIR_IN) || !u->control_length;
	u->setup_pending = true;
	if(s.bRequestType == USB_RECIP_DEVICE && s.bRequest == USB_REQ_SET_ADDRESS && !s.wIndex && !s.wLength && le16_to_cpu(s.wValue) <= 127)
	{
		wr(u, REG_ADDR, le16_to_cpu(s.wValue));
		usb_gadget_set_state(&u->gadget, s.wValue ? USB_STATE_ADDRESS : USB_STATE_DEFAULT);
		control_reply(u, NULL, 0);
		return;
	}

	if((s.bRequestType & (USB_DIR_IN | USB_TYPE_MASK)) == USB_DIR_IN && s.bRequest == USB_REQ_GET_STATUS && u->control_length == 2 && !s.wValue)
	{
		__le16 status = cpu_to_le16((s.bRequestType & USB_RECIP_MASK) == USB_RECIP_DEVICE && u->gadget.is_selfpowered ? 1 : 0);
		control_reply(u, &status, 2);
		return;
	}

	spin_unlock(&u->lock); ret = driver ? driver->setup(&u->gadget, &s) : -ESHUTDOWN;
	spin_lock(&u->lock);
	if(ret < 0 && u->setup_pending)
	{
		wr(u, 0x30, STALL);
		u->setup_pending = false;
	}
}

static void poll_work(struct work_struct *work)
{
	struct eudc *u = container_of(to_delayed_work(work), struct eudc, poll);
	unsigned long flags;
	u64 irq;
	unsigned int i;
	spin_lock_irqsave(&u->lock, flags);
	if(!u->running)
	{
		goto out;
	}

	irq = rd(u, REG_IRQ);
	if(irq)
	{
		wr(u, REG_IRQ, irq);
	}
	if(irq & BUS_RESET)
	{
		u->resetting = true; u->setup_pending = false;
		for(i = 0; i < N_EP; i++)
		{
			cancel_all(&u->ep[i], -ECONNRESET);
		}
		if(u->driver)
		{
			spin_unlock(&u->lock);
			usb_gadget_udc_reset(&u->gadget, u->driver);
			spin_lock(&u->lock);
		}
		u->resetting = false;
		u->gadget.speed = USB_SPEED_HIGH;
		irq &= ~(EP0_DONE | OUT_DONE | IN_DONE);
	}
	for(i = 0; i < N_EP; i++)
	{
		struct eep *ep = &u->ep[i];
		struct ereq *r = head(ep);
		unsigned int n;
		if(!ep->active || !r || !(irq & (i ? (ep->in ? IN_DONE : OUT_DONE) : EP0_DONE)) || (rd(u, epreg(ep)) & START))
		{
			continue;
		}
		n = min_t(u64, rd(u, epreg(ep) + 16), r->req.length);
		if(!ep->in && n)
		{
			rmb();
			memcpy(r->req.buf, ep->bounce, n);
		}
		r->req.actual = n;
		ep->active = false;
		if(!i)
		{
			u->setup_pending = false;
		}
		finish_req(ep, r, (!ep->in && r->req.short_not_ok && n < r->req.length) ? -EREMOTEIO : 0);
		kick(ep);
	}
	if(irq & SETUP)
	{
		handle_setup(u);
	}
	if(u->running)
	{
		schedule_delayed_work(&u->poll, 1);
	}

out:
	spin_unlock_irqrestore(&u->lock, flags);
}

static int start_udc(struct usb_gadget *g, struct usb_gadget_driver *driver)
{
	struct eudc *u = to_udc(g);
	unsigned long flags;
	spin_lock_irqsave(&u->lock, flags);
	u->driver = driver;
	spin_unlock_irqrestore(&u->lock, flags);
	return 0;
}

static int pullup(struct usb_gadget *g, int on)
{
	struct eudc *u = to_udc(g);
	unsigned long flags;
	unsigned int i;
	spin_lock_irqsave(&u->lock, flags);
	if(on && !u->running)
	{
		wr(u, REG_CTRL, RESET);
		wr(u, REG_MASK, 0);
		u->running = true;
		g->speed = USB_SPEED_HIGH;
		wr(u, REG_CTRL, RUN);
		schedule_delayed_work(&u->poll, 1);
	}
	else if (!on && u->running)
	{
		u->running = false; u->setup_pending = false; wr(u, REG_CTRL, RESET);
		for(i = 0; i < N_EP; i++)
		{
			cancel_all(&u->ep[i], -ESHUTDOWN);
		}
		g->speed = USB_SPEED_UNKNOWN;
	}

	spin_unlock_irqrestore(&u->lock, flags);
	if(!on && current_work() != &u->poll.work)
	{
		cancel_delayed_work_sync(&u->poll);
	}

	return 0;
}
static int stop_udc(struct usb_gadget *g)
{
	struct eudc *u = to_udc(g);
	unsigned long flags;
	pullup(g, 0);
	spin_lock_irqsave(&u->lock, flags);
	u->driver = NULL;
	spin_unlock_irqrestore(&u->lock, flags);
	return 0;
}

static const struct usb_gadget_ops gadget_ops = {
	.udc_start = start_udc,
	.udc_stop = stop_udc,
	.pullup = pullup
};

static int __init emex64_udc_init(void)
{
	struct eudc *u;
	unsigned int i;
	int ret;
	pdev = platform_device_register_simple("emex64-udc", -1, NULL, 0);
	if(IS_ERR(pdev))
	{
		return PTR_ERR(pdev);
	}
	u = devm_kzalloc(&pdev->dev, sizeof(*u), GFP_KERNEL); if (!u) { ret = -ENOMEM; goto fail; }
	u->regs = devm_ioremap(&pdev->dev, EMEX64_MMIO_PHYS + 32 * EMEX64_MMIO_PAGE, 0x1000);
	if(!u->regs)
	{
		ret = -ENOMEM;
		goto fail;
	}
	spin_lock_init(&u->lock);
	INIT_DELAYED_WORK(&u->poll, poll_work);
	u->gadget.ops = &gadget_ops; u->gadget.name = "emex64-udc";
	u->gadget.max_speed = USB_SPEED_HIGH;
	u->gadget.speed = USB_SPEED_UNKNOWN;
	u->gadget.quirk_zlp_not_supp = true;
	u->gadget.quirk_stall_not_supp = true;
	INIT_LIST_HEAD(&u->gadget.ep_list);
	for(i = 0; i < N_EP; i++)
	{
		struct eep *ep = &u->ep[i];
		ep->udc = u;
		ep->number = i;
		ep->in = i && !(i & 1); ep->enabled = !i;
		ep->bounce = devm_kmalloc(&pdev->dev, BUF_SIZE, GFP_KERNEL);
		if(!ep->bounce)
		{
			ret = -ENOMEM;
			goto fail;
		}
		INIT_LIST_HEAD(&ep->queue);
		INIT_LIST_HEAD(&ep->ep.ep_list);
		ep->ep.name = names[i];
		ep->ep.ops = &ep_ops;
		ep->ep.caps.type_control = !i;
		ep->ep.caps.type_bulk = !!i;
		ep->ep.caps.dir_in = !i || ep->in;
		ep->ep.caps.dir_out = !i || !ep->in;
		usb_ep_set_maxpacket_limit(&ep->ep, i ? 512 : 64);
		if(i)
		{
			list_add_tail(&ep->ep.ep_list, &u->gadget.ep_list);
		}
		else
		{
			u->gadget.ep0 = &ep->ep;
		}
	}
	wr(u, REG_CTRL, RESET);
	wr(u, REG_MASK, 0);
	ret = usb_add_gadget_udc(&pdev->dev, &u->gadget);
	if(ret)
	{
		goto fail;
	}
	platform_set_drvdata(pdev, u);
	pr_info("emex64-udc: virtual USB gadget controller registered\n");
	return 0;

fail:
	platform_device_unregister(pdev);
	return ret;
}

late_initcall(emex64_udc_init);
MODULE_LICENSE("GPL");
