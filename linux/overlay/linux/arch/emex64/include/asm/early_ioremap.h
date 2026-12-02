/* SPDX-License-Identifier: GPL-2.0 */

#ifndef _ASM_EMEX64_EARLY_IOREMAP_H
#define _ASM_EMEX64_EARLY_IOREMAP_H

#include <linux/types.h>
#include <asm/emex64.h>
#include <asm/page.h>

static inline void *emex64_early_map(resource_size_t phys_addr, unsigned long size)
{
	if(phys_addr < EMEX64_MMIO_PHYS)
	{
		return __va(phys_addr);
	}
	if(phys_addr - EMEX64_MMIO_PHYS + size <= EMEX64_MMIO_PAGES * EMEX64_MMIO_PAGE)
	{
		return (void *)(EMEX64_MMIO_VA + (phys_addr - EMEX64_MMIO_PHYS));
	}
	return NULL;
}

static inline void *early_memremap(resource_size_t phys_addr, unsigned long size)
{
	return emex64_early_map(phys_addr, size);
}

static inline void *early_memremap_ro(resource_size_t phys_addr, unsigned long size)
{
	return emex64_early_map(phys_addr, size);
}

static inline void *early_memremap_prot(resource_size_t phys_addr, unsigned long size, unsigned long prot_val)
{
	return emex64_early_map(phys_addr, size);
}

static inline void early_memunmap(void *addr, unsigned long size)
{
}

#endif /* _ASM_EMEX64_EARLY_IOREMAP_H */
