/* SPDX-License-Identifier: GPL-2.0 */

#ifndef _ASM_EMEX64_IO_H
#define _ASM_EMEX64_IO_H

#include <linux/types.h>
#include <asm/page.h>

void __iomem *ioremap_prot(phys_addr_t addr, size_t size, pgprot_t prot);
#define ioremap_prot ioremap_prot

#include <asm-generic/io.h>

#endif /* _ASM_EMEX64_IO_H */
