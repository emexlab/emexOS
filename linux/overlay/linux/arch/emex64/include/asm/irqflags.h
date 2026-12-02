/* SPDX-License-Identifier: GPL-2.0 */

#ifndef _ASM_EMEX64_IRQFLAGS_H
#define _ASM_EMEX64_IRQFLAGS_H

#include <linux/stringify.h>
#include <asm/csr.h>

static inline unsigned long arch_local_save_flags(void)
{
	return csr_read(CR_STAT);
}

static inline void arch_local_irq_enable(void)
{
	csr_write(CR_STAT, csr_read(CR_STAT) | STAT_IE);
}

static inline void arch_local_irq_disable(void)
{
	csr_write(CR_STAT, csr_read(CR_STAT) & ~STAT_IE);
}

static inline unsigned long arch_local_irq_save(void)
{
	unsigned long flags = csr_read(CR_STAT);
	csr_write(CR_STAT, flags & ~STAT_IE);
	return flags;
}

static inline int arch_irqs_disabled_flags(unsigned long flags)
{
	return !(flags & STAT_IE);
}

static inline int arch_irqs_disabled(void)
{
	return arch_irqs_disabled_flags(arch_local_save_flags());
}

static inline void arch_local_irq_restore(unsigned long flags)
{
	unsigned long stat = csr_read(CR_STAT);
	csr_write(CR_STAT, (stat & ~STAT_IE) | (flags & STAT_IE));
}

#endif /* _ASM_EMEX64_IRQFLAGS_H */
