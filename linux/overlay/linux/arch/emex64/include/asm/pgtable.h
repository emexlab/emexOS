/* SPDX-License-Identifier: GPL-2.0 */

#ifndef _ASM_EMEX64_PGTABLE_H
#define _ASM_EMEX64_PGTABLE_H

#include <asm-generic/pgtable-nop4d.h>
#include <asm/page.h>
#include <asm/pgtable-bits.h>

#define PGDIR_SHIFT			43
#define PUD_SHIFT			33
#define PMD_SHIFT			23

#define PGDIR_SIZE			(1UL << PGDIR_SHIFT)
#define PGDIR_MASK			(~(PGDIR_SIZE - 1))
#define PUD_SIZE			(1UL << PUD_SHIFT)
#define PUD_MASK			(~(PUD_SIZE - 1))
#define PMD_SIZE			(1UL << PMD_SHIFT)
#define PMD_MASK			(~(PMD_SIZE - 1))

#define PTRS_PER_PGD		1024
#define PTRS_PER_PUD		1024
#define PTRS_PER_PMD		1024
#define PTRS_PER_PTE		1024

#define USER_PTRS_PER_PGD	(TASK_SIZE / PGDIR_SIZE)
#define KERNEL_PGD_START	USER_PTRS_PER_PGD

#define VA_BITS				53

#define VMALLOC_START		(PAGE_OFFSET + (1UL << 51))
#define MODULES_END			(VMALLOC_START + (1UL << 46))
#define MODULES_VADDR		(MODULES_END - (1UL << 31))
#define MODULES_LEN			(MODULES_END - MODULES_VADDR)
#define VMALLOC_END			(MODULES_VADDR - 1)

#define FIRST_USER_ADDRESS	0UL

#ifndef __ASSEMBLER__

#include <linux/mm_types.h>
#include <asm/processor.h>

#define _PAGE_BASE			(_PAGE_PRESENT | _PAGE_ACCESSED)

#define PAGE_NONE			__pgprot(_PAGE_PROT_NONE | _PAGE_ACCESSED)
#define PAGE_READ			__pgprot(_PAGE_BASE | _PAGE_USER | _PAGE_READ)
#define PAGE_WRITE			__pgprot(_PAGE_BASE | _PAGE_USER | _PAGE_READ | _PAGE_WRITE)
#define PAGE_EXEC			__pgprot(_PAGE_BASE | _PAGE_USER | _PAGE_EXEC)
#define PAGE_READ_EXEC		__pgprot(_PAGE_BASE | _PAGE_USER | _PAGE_READ | _PAGE_EXEC)
#define PAGE_WRITE_EXEC		__pgprot(_PAGE_BASE | _PAGE_USER | _PAGE_READ | _PAGE_WRITE | _PAGE_EXEC)
#define PAGE_SHARED			PAGE_WRITE
#define PAGE_COPY			PAGE_READ
#define PAGE_READONLY		PAGE_READ
#define PAGE_WRITEONLY		__pgprot(_PAGE_BASE | _PAGE_USER | _PAGE_WRITE)

#define _PAGE_KERNEL		(_PAGE_BASE | _PAGE_DIRTY | _PAGE_READ | _PAGE_WRITE)
#define PAGE_KERNEL			__pgprot(_PAGE_KERNEL)
#define PAGE_KERNEL_EXEC	__pgprot(_PAGE_KERNEL | _PAGE_EXEC)
#define PAGE_KERNEL_RO		__pgprot(_PAGE_BASE | _PAGE_READ)
#define PAGE_KERNEL_RX		__pgprot(_PAGE_BASE | _PAGE_READ | _PAGE_EXEC)
/* a device's registers: read and written by the kernel only, never executed */
#define _PAGE_IOREMAP		(_PAGE_KERNEL | _PAGE_MMIO)
#define PAGE_KERNEL_MMIO	__pgprot(_PAGE_IOREMAP)
#define PAGE_KERNEL_IO		PAGE_KERNEL_MMIO

#define pgprot_noncached(prot)		(prot)
#define pgprot_writecombine(prot)	(prot)

extern pgd_t swapper_pg_dir[PTRS_PER_PGD];
extern unsigned long empty_zero_page[PAGE_SIZE / sizeof(unsigned long)];
#define ZERO_PAGE(vaddr)	(virt_to_page(empty_zero_page))

/* page table entries */

static inline unsigned long pte_pfn(pte_t pte)
{
	return pte_val(pte) >> _PAGE_PFN_SHIFT;
}

#define pte_page(x)	pfn_to_page(pte_pfn(x))

static inline pte_t pfn_pte(unsigned long pfn, pgprot_t prot)
{
	return __pte((pfn << _PAGE_PFN_SHIFT) | pgprot_val(prot));
}

static inline int pte_none(pte_t pte)
{
	return pte_val(pte) == 0;
}
static inline int pte_present(pte_t pte)
{
	return (pte_val(pte) & (_PAGE_PRESENT | _PAGE_PROT_NONE)) != 0;
}
static inline int pte_user(pte_t pte)
{
	return pte_val(pte) & _PAGE_USER;
}
static inline int pte_read(pte_t pte)
{
	return pte_val(pte) & _PAGE_READ;
}
static inline int pte_write(pte_t pte)
{
	return pte_val(pte) & _PAGE_WRITE;
}
static inline int pte_exec(pte_t pte)
{
	return pte_val(pte) & _PAGE_EXEC;
}
static inline int pte_dirty(pte_t pte)
{
	return pte_val(pte) & _PAGE_DIRTY;
}
static inline int pte_young(pte_t pte)
{
	return pte_val(pte) & _PAGE_ACCESSED;
}

#define pte_write pte_write

static inline pte_t pte_wrprotect(pte_t pte)
{
	return __pte(pte_val(pte) & ~_PAGE_WRITE);
}
static inline pte_t pte_mkwrite_novma(pte_t pte)
{
	return __pte(pte_val(pte) | _PAGE_WRITE);
}
static inline pte_t pte_mkclean(pte_t pte)
{
	return __pte(pte_val(pte) & ~_PAGE_DIRTY);
}
static inline pte_t pte_mkdirty(pte_t pte)
{
	return __pte(pte_val(pte) | _PAGE_DIRTY);
}
static inline pte_t pte_mkold(pte_t pte)
{
	return __pte(pte_val(pte) & ~_PAGE_ACCESSED);
}
static inline pte_t pte_mkyoung(pte_t pte)
{
	return __pte(pte_val(pte) | _PAGE_ACCESSED);
}

static inline pte_t pte_modify(pte_t pte, pgprot_t newprot)
{
	return __pte((pte_val(pte) & _PAGE_CHG_MASK) | pgprot_val(newprot));
}

static inline void set_pte(pte_t *ptep, pte_t pte)
{
	WRITE_ONCE(*ptep, pte);
}

#define PFN_PTE_SHIFT	_PAGE_PFN_SHIFT

static inline void set_ptes(struct mm_struct *mm, unsigned long addr, pte_t *ptep, pte_t pte, unsigned int nr)
{
	for(;;)
	{
		set_pte(ptep, pte);
		if(--nr == 0)
		{
			break;
		}
		ptep++;
		pte = __pte(pte_val(pte) + (1UL << _PAGE_PFN_SHIFT));
	}
}
#define set_ptes set_ptes

static inline void pte_clear(struct mm_struct *mm, unsigned long addr, pte_t *ptep)
{
	set_pte(ptep, __pte(0));
}

static inline void update_mmu_cache_range(struct vm_fault *vmf, struct vm_area_struct *vma, unsigned long addr, pte_t *ptep, unsigned int nr)
{
}

#define update_mmu_cache(vma, addr, ptep) \
	update_mmu_cache_range(NULL, vma, addr, ptep, 1)

static inline int pmd_none(pmd_t pmd)
{
	return pmd_val(pmd) == 0;
}
static inline int pmd_present(pmd_t pmd)
{
	return pmd_val(pmd) & _PAGE_PRESENT;
}
static inline int pmd_bad(pmd_t pmd)
{
	return !pmd_present(pmd);
}
static inline int pmd_leaf(pmd_t pmd)
{
	return 0;
}
#define pmd_leaf pmd_leaf
static inline void pmd_clear(pmd_t *pmdp)
{
	WRITE_ONCE(*pmdp, __pmd(0));
}
static inline void set_pmd(pmd_t *pmdp, pmd_t pmd)
{
	WRITE_ONCE(*pmdp, pmd);
}

static inline unsigned long pmd_pfn(pmd_t pmd)
{
	return pmd_val(pmd) >> _PAGE_PFN_SHIFT;
}
#define pmd_page(pmd) pfn_to_page(pmd_pfn(pmd))

static inline unsigned long pmd_page_vaddr(pmd_t pmd)
{
	return (unsigned long)pfn_to_virt(pmd_pfn(pmd));
}

static inline int pud_none(pud_t pud)
{
	return pud_val(pud) == 0;
}
static inline int pud_present(pud_t pud)
{
	return pud_val(pud) & _PAGE_PRESENT;
}
static inline int pud_bad(pud_t pud)
{
	return !pud_present(pud);
}
static inline int pud_leaf(pud_t pud)
{
	return 0;
}
#define pud_leaf pud_leaf
static inline void pud_clear(pud_t *pudp)
{
	WRITE_ONCE(*pudp, __pud(0)); }
static inline void set_pud(pud_t *pudp, pud_t pud)
{
	WRITE_ONCE(*pudp, pud);
}

static inline unsigned long pud_pfn(pud_t pud)
{
	return pud_val(pud) >> _PAGE_PFN_SHIFT;
}
#define pud_page(pud)	pfn_to_page(pud_pfn(pud))

static inline pmd_t *pud_pgtable(pud_t pud)
{
	return (pmd_t *)pfn_to_virt(pud_pfn(pud));
}

static inline int p4d_none(p4d_t p4d)
{
	return pgd_val(p4d.pgd) == 0;
}
static inline int p4d_present(p4d_t p4d)
{
	return pgd_val(p4d.pgd) & _PAGE_PRESENT;
}
static inline int p4d_bad(p4d_t p4d)
{
	return !p4d_present(p4d);
}
static inline void p4d_clear(p4d_t *p4dp)
{
	WRITE_ONCE(*p4dp, (p4d_t){ __pgd(0) });
}
static inline void set_p4d(p4d_t *p4dp, p4d_t p4d)
{
	WRITE_ONCE(*p4dp, p4d);
}

static inline unsigned long p4d_pfn(p4d_t p4d)
{
	return pgd_val(p4d.pgd) >> _PAGE_PFN_SHIFT;
}
#define p4d_page(p4d) pfn_to_page(p4d_pfn(p4d))

static inline pud_t *p4d_pgtable(p4d_t p4d)
{
	return (pud_t *)pfn_to_virt(p4d_pfn(p4d));
}

#define pgd_ERROR(e) pr_err("%s:%d: bad pgd %016lx.\n", __FILE__, __LINE__, pgd_val(e))
#define pud_ERROR(e) pr_err("%s:%d: bad pud %016lx.\n", __FILE__, __LINE__, pud_val(e))
#define pmd_ERROR(e) pr_err("%s:%d: bad pmd %016lx.\n", __FILE__, __LINE__, pmd_val(e))
#define pte_ERROR(e) pr_err("%s:%d: bad pte %016lx.\n", __FILE__, __LINE__, pte_val(e))

/* swap entries */

#define MAX_SWAPFILES_CHECK() BUILD_BUG_ON(MAX_SWAPFILES_SHIFT > __SWP_TYPE_BITS)

#define __swp_type(x) (((x).val >> __SWP_TYPE_SHIFT) & ((1UL << __SWP_TYPE_BITS) - 1))
#define __swp_offset(x)	((x).val >> __SWP_OFFSET_SHIFT)
#define __swp_entry(type, offset) ((swp_entry_t) { ((type) << __SWP_TYPE_SHIFT) | ((offset) << __SWP_OFFSET_SHIFT) })
#define __pte_to_swp_entry(pte) ((swp_entry_t) { pte_val(pte) })
#define __swp_entry_to_pte(x) ((pte_t) { (x).val })

static inline bool pte_swp_exclusive(pte_t pte)
{
	return pte_val(pte) & _PAGE_SWP_EXCLUSIVE;
}

static inline pte_t pte_swp_mkexclusive(pte_t pte)
{
	return __pte(pte_val(pte) | _PAGE_SWP_EXCLUSIVE);
}

static inline pte_t pte_swp_clear_exclusive(pte_t pte)
{
	return __pte(pte_val(pte) & ~_PAGE_SWP_EXCLUSIVE);
}

#define kern_addr_valid(addr) (1)

void paging_init(void);

#endif /* __ASSEMBLER__ */

#endif /* _ASM_EMEX64_PGTABLE_H */
