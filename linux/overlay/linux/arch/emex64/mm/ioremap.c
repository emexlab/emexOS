/* SPDX-License-Identifier: GPL-2.0 */

#include <linux/export.h>
#include <linux/io.h>
#include <linux/mm.h>
#include <asm/emex64.h>

void __iomem *ioremap_prot(phys_addr_t addr, size_t size, pgprot_t prot)
{
	phys_addr_t last = addr + size - 1;
	unsigned long flags;

	if(!size || last < addr)
	{
		return NULL;
	}

	if(last < EMEX64_MMIO_PHYS)
	{
		return (void __iomem *)__va(addr);
	}

	if(addr < EMEX64_MMIO_PHYS || (last >> 54))
	{
		return NULL;
	}

	if(last - EMEX64_MMIO_PHYS < EMEX64_MMIO_PAGES * EMEX64_MMIO_PAGE)
	{
		return (void __iomem *)(EMEX64_MMIO_VA + (addr - EMEX64_MMIO_PHYS));
	}

	flags = (pgprot_val(prot) & ~(_PAGE_USER | _PAGE_EXEC)) | _PAGE_IOREMAP;
	return generic_ioremap_prot(addr - EMEX64_MMIO_PHYS, size, __pgprot(flags));
}
EXPORT_SYMBOL(ioremap_prot);
