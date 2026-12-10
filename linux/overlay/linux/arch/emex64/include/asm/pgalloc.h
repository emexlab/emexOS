/* SPDX-License-Identifier: GPL-2.0 */

#ifndef _ASM_EMEX64_PGALLOC_H
#define _ASM_EMEX64_PGALLOC_H

#include <linux/mm.h>
#include <asm/tlb.h>

#define __HAVE_ARCH_PGD_FREE
#include <asm-generic/pgalloc.h>

static inline void pmd_populate_kernel(struct mm_struct *mm, pmd_t *pmd, pte_t *pte)
{
	set_pmd(pmd, __pmd((virt_to_pfn(pte) << _PAGE_PFN_SHIFT) | _PAGE_TABLE));
}

static inline void pmd_populate(struct mm_struct *mm, pmd_t *pmd, pgtable_t pte)
{
	set_pmd(pmd, __pmd((page_to_pfn(pte) << _PAGE_PFN_SHIFT) | _PAGE_TABLE));
}

static inline void pud_populate(struct mm_struct *mm, pud_t *pud, pmd_t *pmd)
{
	set_pud(pud, __pud((virt_to_pfn(pmd) << _PAGE_PFN_SHIFT) | _PAGE_TABLE));
}

static inline void p4d_populate(struct mm_struct *mm, p4d_t *p4d, pud_t *pud)
{
	set_p4d(p4d, (p4d_t){ __pgd((virt_to_pfn(pud) << _PAGE_PFN_SHIFT) | _PAGE_TABLE) });
}

pgd_t *pgd_alloc(struct mm_struct *mm);

static inline void pgd_free(struct mm_struct *mm, pgd_t *pgd)
{
	free_page((unsigned long)pgd);
}

#define __pte_free_tlb(tlb, pte, addr)	tlb_remove_ptdesc((tlb), page_ptdesc(pte))
#define __pmd_free_tlb(tlb, pmd, addr)	tlb_remove_ptdesc((tlb), virt_to_ptdesc(pmd))
#define __pud_free_tlb(tlb, pud, addr)	tlb_remove_ptdesc((tlb), virt_to_ptdesc(pud))

#endif /* _ASM_EMEX64_PGALLOC_H */
