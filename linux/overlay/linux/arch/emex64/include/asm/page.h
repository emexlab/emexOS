/* SPDX-License-Identifier: GPL-2.0 */

#ifndef _ASM_EMEX64_PAGE_H
#define _ASM_EMEX64_PAGE_H

#include <linux/const.h>
#include <vdso/page.h>

#define PAGE_OFFSET			_AC(CONFIG_PAGE_OFFSET, UL)
#define KERNEL_LINK_ADDR	PAGE_OFFSET

#define KERNEL_LOAD			_AC(0x1000000, UL)
#define EFI_HEADER_SIZE		0x1000

#ifdef CONFIG_RANDOMIZE_BASE
#define EARLY_MAP	(_AC(1, UL) << 30)
#else
#define EARLY_MAP	(_AC(64, UL) << 20)
#endif /* CONFIG_RANDOMIZE_BASE */

#ifndef __ASSEMBLER__

#include <linux/pfn.h>

#define clear_page(page)					memset((page), 0, PAGE_SIZE)
#define copy_page(to, from)					memcpy((to), (from), PAGE_SIZE)
#define clear_user_page(page, vaddr, pg)	clear_page(page)
#define copy_user_page(to, from, vaddr, pg)	copy_page(to, from)

typedef struct {
	unsigned long pte;
} pte_t;
typedef struct {
	unsigned long pmd;
} pmd_t;
typedef struct {
	unsigned long pud;
} pud_t;
typedef struct {
	unsigned long pgd;
} pgd_t;
typedef struct
{
	unsigned long pgprot;
} pgprot_t;
typedef struct page *pgtable_t;

#define pte_val(x)		((x).pte)
#define pmd_val(x)		((x).pmd)
#define pud_val(x)		((x).pud)
#define pgd_val(x)		((x).pgd)
#define pgprot_val(x)	((x).pgprot)

#define __pte(x)		((pte_t) { (x) })
#define __pmd(x)		((pmd_t) { (x) })
#define __pud(x)		((pud_t) { (x) })
#define __pgd(x)		((pgd_t) { (x) })
#define __pgprot(x)		((pgprot_t) { (x) })

#define __pa(x)			((unsigned long)(x) - PAGE_OFFSET)
#define __va(x)			((void *)((unsigned long)(x) + PAGE_OFFSET))
#define __pa_symbol(x)	__pa(RELOC_HIDE((unsigned long)(x), 0))

#define ARCH_PFN_OFFSET		0UL
#define phys_to_pfn(p)		((unsigned long)(p) >> PAGE_SHIFT)
#define pfn_to_phys(pfn)	((phys_addr_t)(pfn) << PAGE_SHIFT)

#define virt_to_pfn(kaddr)		(__pa(kaddr) >> PAGE_SHIFT)
#define pfn_to_virt(pfn)		__va((pfn) << PAGE_SHIFT)
#define virt_to_page(kaddr)		pfn_to_page(virt_to_pfn(kaddr))
#define page_to_virt(page)		pfn_to_virt(page_to_pfn(page))
#define virt_addr_valid(kaddr)	((unsigned long)(kaddr) >= PAGE_OFFSET && pfn_valid(virt_to_pfn(kaddr)))

#endif /* __ASSEMBLER__ */

#include <asm-generic/memory_model.h>
#include <asm-generic/getorder.h>

#endif /* _ASM_EMEX64_PAGE_H */
