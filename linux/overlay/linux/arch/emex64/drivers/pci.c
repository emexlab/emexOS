/* SPDX-License-Identifier: GPL-2.0 */

#include <linux/init.h>
#include <linux/io.h>
#include <linux/kernel.h>
#include <linux/mutex.h>
#include <linux/spinlock.h>
#include <asm/emex64.h>
#include <asm/setup.h>

#define PCIE_MMIO_BASE		0x18
#define PCIE_MMIO_SIZE		0x20

#define CFG_ID				0x00
#define CFG_CONTROL			0x08
#define CFG_IRQ				0x18
#define CFG_BAR(n)			(0x40 + (n) * 0x10)
#define CFG_BAR_SIZE(n)		(0x48 + (n) * 0x10)

static DEFINE_SPINLOCK(bar_lock);
static unsigned long bar_next;

static DEFINE_MUTEX(ecam_lock);
static unsigned long ecam;

static unsigned long pci_cfg(unsigned int dev)
{
	if(!READ_ONCE(ecam))
	{
		mutex_lock(&ecam_lock);
		if(!ecam)
		{
			WRITE_ONCE(ecam, (unsigned long)ioremap(EMEX64_ECAM_PHYS, EMEX64_ECAM_SIZE));
			if(!ecam)
			{
				pr_err("PCI: the configuration space could not be mapped\n");
			}
		}
		mutex_unlock(&ecam_lock);
	}
	return ecam ? ecam + ((unsigned long)dev << 16) : 0;
}

static bool bar_in_aperture(unsigned long base, unsigned long size)
{
	unsigned long ap = emex64_read(EMEX64_PCIE + PCIE_MMIO_BASE);
	unsigned long aps = emex64_read(EMEX64_PCIE + PCIE_MMIO_SIZE);
	return base >= ap && base + size <= ap + aps;
}

static unsigned long bar_taken(unsigned long base, unsigned long size)
{
	unsigned int dev, n;

	/* (under bar_lock: the space is mapped by then, the slot was found through it) */
	if(!ecam)
	{
		return 0;
	}
	for(dev = 0; dev < 32; dev++)
	{
		unsigned long cfg = ecam + ((unsigned long)dev << 16);

		if(emex64_read(cfg + CFG_ID) == ~0UL)
		{
			continue;
		}

		for(n = 0; n < 6; n++)
		{
			unsigned long b = emex64_read(cfg + CFG_BAR(n));
			unsigned long s = emex64_read(cfg + CFG_BAR_SIZE(n));

			if(s && bar_in_aperture(b, s) && b < base + size && base < b + s)
			{
				return b;
			}
		}
	}

	return 0;
}

static unsigned long bar_alloc(unsigned long size)
{
	unsigned long ap = emex64_read(EMEX64_PCIE + PCIE_MMIO_BASE);
	unsigned long aps = emex64_read(EMEX64_PCIE + PCIE_MMIO_SIZE);
	unsigned long base, taken;

	spin_lock(&bar_lock);
	if(!bar_next)
	{
		bar_next = ap + aps;
	}

	base = (bar_next - size) & ~(size - 1);
	while(base >= ap && (taken = bar_taken(base, size)))
	{
		base = (taken - size) & ~(size - 1);
	}
	bar_next = base;
	spin_unlock(&bar_lock);
	return base >= ap ? base : 0;
}

unsigned long emex64_pci_slot(unsigned int dev, unsigned int *vendor, unsigned int *device)
{
	unsigned long cfg;
	unsigned long id;

	if(dev >= 32)
	{
		return 0;
	}
	cfg = pci_cfg(dev);
	if(!cfg)
	{
		return 0;
	}
	id = emex64_read(cfg + CFG_ID);
	if(id == ~0UL)
	{
		return 0;
	}
	*vendor = id & 0xffff;
	*device = (id >> 16) & 0xffff;
	return cfg;
}

void emex64_pci_resources(unsigned long cfg, unsigned long *bar0, unsigned int *irq)
{
	unsigned long base = emex64_read(cfg + CFG_BAR(0));
	unsigned long size = emex64_read(cfg + CFG_BAR_SIZE(0));

	if(size && !bar_in_aperture(base, size))
	{
		emex64_write(cfg + CFG_CONTROL, 0);
		base = bar_alloc(size);
		emex64_write(cfg + CFG_BAR(0), base);
	}

	*bar0 = base && size ? (unsigned long)ioremap(base, size) : 0;
	*irq = emex64_read(cfg + CFG_IRQ);
}

unsigned long emex64_pci_bar0(unsigned long cfg)
{
	return emex64_read(cfg + CFG_BAR(0));
}

unsigned long emex64_pci_find(unsigned int vendor, unsigned int device, unsigned long *bar0, unsigned int *irq)
{
	unsigned int dev, v, d;

	for(dev = 0; dev < 32; dev++)
	{
		unsigned long cfg = emex64_pci_slot(dev, &v, &d);

		if(!cfg || v != vendor || d != device)
		{
			continue;
		}
		emex64_pci_resources(cfg, bar0, irq);
		return cfg;
	}

	return 0;
}

void emex64_pci_enable(unsigned long cfg, unsigned long control)
{
	emex64_write(cfg + CFG_CONTROL, control);
}
