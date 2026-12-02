/* SPDX-License-Identifier: GPL-2.0 */

#ifndef _ASM_EMEX64_MMU_CONTEXT_H
#define _ASM_EMEX64_MMU_CONTEXT_H

#include <linux/mm_types.h>
#include <asm/csr.h>
#include <asm/page.h>

static inline unsigned long emex64_ptb(pgd_t *pgd)
{
	unsigned long pfn = __pa(pgd) >> PAGE_SHIFT;
	return ((pfn & 0xffff) << PTB_ASID_SHIFT) | (pfn << 8) | PTB_ON;
}

static inline void switch_mm(struct mm_struct *prev, struct mm_struct *next, struct task_struct *tsk)
{
	if(prev != next)
	{
		csr_write(CR_PTB, emex64_ptb(next->pgd));
	}
}

#define switch_mm switch_mm

#include <asm-generic/mm_hooks.h>
#include <asm-generic/mmu_context.h>

#endif /* _ASM_EMEX64_MMU_CONTEXT_H */
