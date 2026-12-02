/* SPDX-License-Identifier: GPL-2.0 */

#include <linux/etherdevice.h>
#include <linux/init.h>
#include <linux/interrupt.h>
#include <linux/module.h>
#include <linux/netdevice.h>
#include <linux/platform_device.h>
#include <linux/slab.h>
#include <asm/emex64.h>
#include <asm/io.h>
#include <asm/setup.h>

#define NET_DEVICE		0x0004

#define NET_CAP			0x00
#define NET_CTRL		0x08
#define NET_STATUS		0x10
#define NET_MAC			0x18
#define NET_IS			0x20
#define NET_IE			0x28
#define NET_TX_BASE		0x40
#define NET_TX_COUNT		0x48
#define NET_TX_HEAD		0x50
#define NET_TX_TAIL		0x58
#define NET_RX_BASE		0x60
#define NET_RX_COUNT		0x68
#define NET_RX_HEAD		0x70
#define NET_RX_TAIL		0x78
#define NET_DROPS		0x80

#define CTRL_RX			BIT(0)
#define CTRL_TX			BIT(1)
#define CTRL_RESET		BIT(2)
#define STATUS_LINK		BIT(0)
#define IS_RX			BIT(0)

#define DESC_DONE		BIT(0)
#define DESC_ERROR		BIT(1)

#define RING			256
#define BUF_SIZE		2048
#define MAX_FRAME		1514

struct e64net_desc {
	u64 addr;
	u64 len;
	u64 status;
	u64 reserved;
};

struct e64net {
	struct net_device *ndev;
	struct napi_struct napi;
	unsigned long regs;
	unsigned int irq;
	struct e64net_desc *tx, *rx;
	void *tx_buf[RING], *rx_buf[RING];
	u64 tx_tail;
	u64 rx_next;
	u64 drops;
};

static inline u64 e64net_read(struct e64net *p, unsigned int reg)
{
	return emex64_read(p->regs + reg);
}

static inline void e64net_write(struct e64net *p, unsigned int reg, u64 v)
{
	emex64_write(p->regs + reg, v);
}

static void e64net_free_rings(struct e64net *p)
{
	unsigned int i;

	for(i = 0; i < RING; i++)
	{
		kfree(p->tx_buf[i]);
		kfree(p->rx_buf[i]);
		p->tx_buf[i] = p->rx_buf[i] = NULL;
	}
	kfree(p->tx);
	kfree(p->rx);
	p->tx = p->rx = NULL;
}

static int e64net_alloc_rings(struct e64net *p)
{
	unsigned int i;

	p->tx = kzalloc(RING * sizeof(struct e64net_desc), GFP_KERNEL);
	p->rx = kzalloc(RING * sizeof(struct e64net_desc), GFP_KERNEL);
	if(!p->tx || !p->rx)
	{
		goto fail;
	}
	for(i = 0; i < RING; i++)
	{
		p->tx_buf[i] = kmalloc(BUF_SIZE, GFP_KERNEL);
		p->rx_buf[i] = kmalloc(BUF_SIZE, GFP_KERNEL);
		if(!p->tx_buf[i] || !p->rx_buf[i])
		{
			goto fail;
		}
	}
	return 0;
fail:
	e64net_free_rings(p);
	return -ENOMEM;
}

static irqreturn_t e64net_interrupt(int irq, void *dev_id)
{
	struct e64net *p = dev_id;
	u64 is = e64net_read(p, NET_IS);

	if(!is)
	{
		return IRQ_NONE;
	}
	e64net_write(p, NET_IE, 0);
	e64net_write(p, NET_IS, is);
	napi_schedule(&p->napi);
	return IRQ_HANDLED;
}

static int e64net_poll(struct napi_struct *napi, int budget)
{
	struct e64net *p = container_of(napi, struct e64net, napi);
	struct net_device *ndev = p->ndev;
	u64 head = e64net_read(p, NET_RX_HEAD);
	int done = 0;

	while(done < budget && p->rx_next != head)
	{
		unsigned int i = p->rx_next % RING;
		struct e64net_desc *d = &p->rx[i];
		u64 len, status;
		rmb();
		len = READ_ONCE(d->len);
		status = READ_ONCE(d->status);
		if((status & DESC_ERROR) || len < ETH_HLEN || len > MAX_FRAME)
		{
			ndev->stats.rx_errors++;
		}
		else
		{
			struct sk_buff *skb = napi_alloc_skb(napi, len);

			if(!skb)
			{
				ndev->stats.rx_dropped++;
			}
			else
			{
				skb_put_data(skb, p->rx_buf[i], len);
				skb->protocol = eth_type_trans(skb, ndev);
				ndev->stats.rx_packets++;
				ndev->stats.rx_bytes += len;
				napi_gro_receive(napi, skb);
			}
		}

		/* the buffer goes back on the ring */
		d->len = BUF_SIZE;
		d->status = 0;
		p->rx_next++;
		done++;
		if(p->rx_next == head)
		{
			head = e64net_read(p, NET_RX_HEAD);
		}
	}

	wmb();
	e64net_write(p, NET_RX_TAIL, p->rx_next + RING);

	ndev->stats.rx_missed_errors = e64net_read(p, NET_DROPS) - p->drops;

	if(done < budget && napi_complete_done(napi, done))
	{
		e64net_write(p, NET_IE, IS_RX);
	}
	return done;
}

static netdev_tx_t e64net_start_xmit(struct sk_buff *skb, struct net_device *ndev)
{
	struct e64net *p = netdev_priv(ndev);
	unsigned int len = skb->len, i;
	struct e64net_desc *d;

	if(len > MAX_FRAME)
	{
		ndev->stats.tx_dropped++;
		dev_kfree_skb_any(skb);
		return NETDEV_TX_OK;
	}
	if(p->tx_tail - e64net_read(p, NET_TX_HEAD) >= RING)
	{
		netif_stop_queue(ndev);
		return NETDEV_TX_BUSY;
	}

	i = p->tx_tail % RING;
	skb_copy_bits(skb, 0, p->tx_buf[i], len);
	if(len < ETH_ZLEN)
	{
		memset(p->tx_buf[i] + len, 0, ETH_ZLEN - len);
		len = ETH_ZLEN;
	}
	d = &p->tx[i];
	d->addr = __pa(p->tx_buf[i]);
	d->len = len;
	d->status = 0;
	wmb();

	p->tx_tail++;
	e64net_write(p, NET_TX_TAIL, p->tx_tail);
	if(READ_ONCE(d->status) & DESC_ERROR)
	{
		ndev->stats.tx_errors++;
	}
	else
	{
		ndev->stats.tx_packets++;
		ndev->stats.tx_bytes += len;
	}
	dev_consume_skb_any(skb);
	return NETDEV_TX_OK;
}

static int e64net_open(struct net_device *ndev)
{
	struct e64net *p = netdev_priv(ndev);
	unsigned int i;
	int ret;

	ret = e64net_alloc_rings(p);
	if(ret)
	{
		return ret;
	}

	e64net_write(p, NET_CTRL, CTRL_RESET);
	e64net_write(p, NET_TX_BASE, __pa(p->tx));
	e64net_write(p, NET_TX_COUNT, RING);
	e64net_write(p, NET_RX_BASE, __pa(p->rx));
	e64net_write(p, NET_RX_COUNT, RING);
	for(i = 0; i < RING; i++)
	{
		p->rx[i].addr = __pa(p->rx_buf[i]);
		p->rx[i].len = BUF_SIZE;
		p->rx[i].status = 0;
	}
	p->tx_tail = 0;
	p->rx_next = 0;
	p->drops = e64net_read(p, NET_DROPS);
	wmb();
	e64net_write(p, NET_RX_TAIL, RING);

	ret = request_irq(p->irq, e64net_interrupt, 0, ndev->name, p);
	if(ret)
	{
		e64net_write(p, NET_CTRL, CTRL_RESET);
		e64net_free_rings(p);
		return ret;
	}
	napi_enable(&p->napi);
	e64net_write(p, NET_CTRL, CTRL_RX | CTRL_TX);
	e64net_write(p, NET_IE, IS_RX);

	if(e64net_read(p, NET_STATUS) & STATUS_LINK)
	{
		netif_carrier_on(ndev);
	}
	else
	{
		netif_carrier_off(ndev);
	}
	netif_start_queue(ndev);
	return 0;
}

static int e64net_stop(struct net_device *ndev)
{
	struct e64net *p = netdev_priv(ndev);
	netif_stop_queue(ndev);
	e64net_write(p, NET_IE, 0);
	napi_disable(&p->napi);
	free_irq(p->irq, p);
	e64net_write(p, NET_CTRL, CTRL_RESET);
	netif_carrier_off(ndev);
	e64net_free_rings(p);
	return 0;
}

static const struct net_device_ops e64net_ops = {
	.ndo_open				= e64net_open,
	.ndo_stop				= e64net_stop,
	.ndo_start_xmit			= e64net_start_xmit,
	.ndo_set_mac_address	= eth_mac_addr,
	.ndo_validate_addr		= eth_validate_addr,
};

static int __init e64net_init(void)
{
	struct platform_device *pdev;
	struct net_device *ndev;
	struct e64net *p;
	unsigned long cfg, bar, mac;
	unsigned int irq, i;
	u8 addr[ETH_ALEN];
	int ret;

	cfg = emex64_pci_find(EMEX64_PCI_VENDOR, NET_DEVICE, &bar, &irq);
	if(!cfg || !bar)
	{
		return -ENODEV;
	}
	emex64_pci_enable(cfg, EMEX64_PCI_MEM | EMEX64_PCI_MASTER | EMEX64_PCI_IRQ);

	pdev = platform_device_register_simple("emex64-net", -1, NULL, 0);
	if(IS_ERR(pdev))
	{
		return PTR_ERR(pdev);
	}

	ndev = alloc_etherdev(sizeof(struct e64net));
	if(!ndev)
	{
		platform_device_unregister(pdev);
		return -ENOMEM;
	}
	SET_NETDEV_DEV(ndev, &pdev->dev);
	p = netdev_priv(ndev);
	p->ndev = ndev;
	p->regs = bar;
	p->irq = irq;
	e64net_write(p, NET_CTRL, CTRL_RESET);

	mac = e64net_read(p, NET_MAC);
	for(i = 0; i < ETH_ALEN; i++)
	{
		addr[i] = mac >> (8 * i);
	}
	if(is_valid_ether_addr(addr))
	{
		eth_hw_addr_set(ndev, addr);
	}
	else
	{
		eth_hw_addr_random(ndev);
	}

	ndev->netdev_ops = &e64net_ops;
	ndev->min_mtu = ETH_MIN_MTU;
	ndev->max_mtu = ETH_DATA_LEN;
	netif_napi_add(ndev, &p->napi, e64net_poll);

	ret = register_netdev(ndev);
	if(ret)
	{
		netif_napi_del(&p->napi);
		free_netdev(ndev);
		platform_device_unregister(pdev);
		return ret;
	}
	netdev_info(ndev, "emex64 network controller, %pM, irq %u\n", ndev->dev_addr, irq);
	return 0;
}

device_initcall(e64net_init);
