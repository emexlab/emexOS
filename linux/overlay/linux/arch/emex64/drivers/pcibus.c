/* SPDX-License-Identifier: GPL-2.0 */

#include <linux/init.h>
#include <linux/io.h>
#include <linux/kernel.h>
#include <linux/ioport.h>
#include <linux/pci.h>
#include <asm/emex64.h>

#define PCIE_MMIO_BASE		0x18
#define PCIE_MMIO_SIZE		0x20
#define PCIE_PCI_ECAM		0x38
#define PCI_ECAM_SIZE		(256UL << 12)

static unsigned long pci_ecam;

static unsigned long emex64_pci_quad(struct pci_bus *bus, unsigned int devfn, int where)
{
	if(!pci_ecam || bus->number != 0 || devfn > 0xff || where < 0 || where >= 4096)
	{
		return 0;
	}
	return pci_ecam + ((unsigned long)devfn << 12) + (where & ~7);
}

static unsigned long emex64_pci_mask(int size)
{
	return size == 1 ? 0xffUL : size == 2 ? 0xffffUL : 0xffffffffUL;
}

static int emex64_pci_read(struct pci_bus *bus, unsigned int devfn, int where, int size, u32 *val)
{
	unsigned long at = emex64_pci_quad(bus, devfn, where);

	if(!at)
	{
		*val = ~0U;
		return PCIBIOS_DEVICE_NOT_FOUND;
	}
	*val = (emex64_read(at) >> ((where & 7) * 8)) & emex64_pci_mask(size);
	return PCIBIOS_SUCCESSFUL;
}

static int emex64_pci_write(struct pci_bus *bus, unsigned int devfn, int where, int size, u32 val)
{
	unsigned long at = emex64_pci_quad(bus, devfn, where);
	unsigned int shift = (where & 7) * 8;
	unsigned long mask = emex64_pci_mask(size) << shift;

	if(!at)
	{
		return PCIBIOS_DEVICE_NOT_FOUND;
	}
	emex64_write(at, (emex64_read(at) & ~mask) | (((unsigned long)val << shift) & mask));
	return PCIBIOS_SUCCESSFUL;
}

static struct pci_ops emex64_pci_ops = {
	.read = emex64_pci_read,
	.write = emex64_pci_write,
};

static struct resource emex64_pci_busses = {
	.name = "emex64 PCIe",
	.start = 0,
	.end = 0,
	.flags = IORESOURCE_BUS,
};

static struct resource emex64_pci_memory = {
	.name = "emex64 PCIe memory",
	.flags = IORESOURCE_MEM,
};

static int __init emex64_pci_init(void)
{
	struct pci_host_bridge *bridge;
	unsigned long base, size;
	int err;

	base = emex64_read(EMEX64_PCIE + PCIE_PCI_ECAM);
	if(!base || base == ~0UL)
	{
		pr_info("PCI: this machine does not describe its PCIe bus as PCI does\n");
		return 0;
	}
	pci_ecam = (unsigned long)ioremap(base, PCI_ECAM_SIZE);
	if(!pci_ecam)
	{
		pr_err("PCI: the configuration space could not be mapped\n");
		return -ENOMEM;
	}

	base = emex64_read(EMEX64_PCIE + PCIE_MMIO_BASE);
	size = emex64_read(EMEX64_PCIE + PCIE_MMIO_SIZE);
	emex64_pci_memory.start = base;
	emex64_pci_memory.end = base + size - 1;

	bridge = pci_alloc_host_bridge(0);
	if(!bridge)
	{
		return -ENOMEM;
	}
	pci_add_resource(&bridge->windows, &emex64_pci_busses);
	pci_add_resource(&bridge->windows, &emex64_pci_memory);
	bridge->ops = &emex64_pci_ops;
	bridge->busnr = 0;

	pci_add_flags(PCI_PROBE_ONLY);

	err = pci_scan_root_bus_bridge(bridge);
	if(err)
	{
		pr_err("PCI: the bus could not be listed (%d)\n", err);
		pci_free_host_bridge(bridge);
		return err;
	}
	pci_bus_add_devices(bridge->bus);
	return 0;
}

late_initcall(emex64_pci_init);
