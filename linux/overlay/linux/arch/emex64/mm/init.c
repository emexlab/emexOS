/* SPDX-License-Identifier: GPL-2.0 */

#include <linux/init.h>
#include <linux/kstrtox.h>
#include <linux/memblock.h>
#include <linux/mm.h>
#include <linux/pgtable.h>
#include <linux/sizes.h>
#include <linux/console.h>
#include <asm/mmu_context.h>
#include <asm/pgalloc.h>
#include <asm/emex64.h>
#include <asm/sections.h>
#include <asm/tlbflush.h>

pgd_t swapper_pg_dir[PTRS_PER_PGD] __page_aligned_bss;
unsigned long empty_zero_page[PAGE_SIZE / sizeof(unsigned long)] __page_aligned_bss;
EXPORT_SYMBOL(empty_zero_page);

static void *__init early_table(void)
{
	void *p = memblock_alloc(PAGE_SIZE, PAGE_SIZE);
	if(!p)
	{
		/* Sam give us our RAM BACK! :< */
		panic("no memory for page tables\n");
	}
	return p;
}

static pud_t *__init early_pud(unsigned long va)
{
	p4d_t *p4d = (p4d_t *)(swapper_pg_dir + pgd_index(va));
	if(p4d_none(*p4d))
	{
		p4d_populate(&init_mm, p4d, early_table());
	}
	return pud_offset(p4d, va);
}

static pte_t *__init early_pte(unsigned long va)
{
	pud_t *pud = early_pud(va);
	pmd_t *pmd;

	if(pud_none(*pud))
	{
		pud_populate(&init_mm, pud, early_table());
	}
	pmd = pmd_offset(pud, va);
	if(pmd_none(*pmd))
	{
		pmd_populate_kernel(&init_mm, pmd, early_table());
	}
	return pte_offset_kernel(pmd, va);
}

static pgprot_t __init linear_prot(phys_addr_t pa)
{
	if(pa >= __pa_symbol(_text) && pa < __pa_symbol(_etext))
	{
		return PAGE_KERNEL_RX;
	}
	if(pa >= __pa_symbol(__init_begin) && pa < __pa_symbol(__init_end))
	{
		return PAGE_KERNEL_EXEC;
	}
	return PAGE_KERNEL;
}

static void __init map_linear(phys_addr_t from, phys_addr_t to, bool grow)
{
	phys_addr_t start, end, pa;
	u64 i;

	for_each_mem_range(i, &start, &end)
	{
		start = max(start, from);
		end = min(end, to);
		for(pa = start & PAGE_MASK; pa < end; pa += PAGE_SIZE)
		{
			if(grow && !(pa & (PMD_SIZE - 1)))
			{
				memblock_set_current_limit(pa);
			}
			set_pte(early_pte((unsigned long)__va(pa)), pfn_pte(PFN_DOWN(pa), linear_prot(pa)));
		}
	}
}

static void __init map_mmio(void)
{
	unsigned long i;

	BUILD_BUG_ON(pgd_index(EMEX64_MMIO_VA) != EMEX64_MMIO_PGD);
	BUILD_BUG_ON(pud_index(EMEX64_MMIO_VA) != EMEX64_MMIO_PUD);
	BUILD_BUG_ON(pmd_index(EMEX64_MMIO_VA) != EMEX64_MMIO_PMD);
	BUILD_BUG_ON(pte_index(EMEX64_MMIO_VA) + EMEX64_MMIO_PAGES > PTRS_PER_PTE);
	BUILD_BUG_ON(EMEX64_MMIO_VA < MODULES_END);

	for(i = 0; i < EMEX64_MMIO_PAGES; i++)
	{
		set_pte(early_pte(EMEX64_MMIO_VA + i * PAGE_SIZE), pfn_pte(i, PAGE_KERNEL_MMIO));
	}
}

void __init paging_init(void)
{
	unsigned long max_zone_pfns[MAX_NR_ZONES] = { 0 };
	unsigned long va;

	memblock_set_bottom_up(true);
	map_linear(0, EARLY_MAP, false);
	map_linear(__pa_symbol(_text), PAGE_ALIGN(__pa_symbol(_end)), false);
	map_mmio();
	csr_write(CR_PTB, emex64_ptb(swapper_pg_dir));
	map_linear(EARLY_MAP, memblock_end_of_DRAM(), true);
	for(va = VMALLOC_START; va < VMALLOC_END; va += PGDIR_SIZE)
	{
		early_pud(va);
	}
	memblock_set_bottom_up(false);
	memblock_set_current_limit(MEMBLOCK_ALLOC_ANYWHERE);
	memblock_allow_resize();

	max_zone_pfns[ZONE_NORMAL] = max_low_pfn;
	free_area_init(max_zone_pfns);

	extern struct console early_uart_console;
	register_console(&early_uart_console);
}

static void set_linear_prot(unsigned long start, unsigned long end, pgprot_t prot)
{
	unsigned long va;

	for(va = start & PAGE_MASK; va < end; va += PAGE_SIZE)
	{
		pmd_t *pmd = pmd_offset(pud_offset(p4d_offset(pgd_offset_k(va), va), va), va);
		pte_t *ptep = pte_offset_kernel(pmd, va);
		set_pte(ptep, pfn_pte(pte_pfn(ptep_get(ptep)), prot));
	}

	flush_tlb_kernel_range(start, end);
}

bool emex64_ktrr __ro_after_init = true;

static int __init ktrr_param(char *s)
{
	return kstrtobool(s, &emex64_ktrr) ? -EINVAL : 0;
}
early_param("ktrr", ktrr_param);

static void ktrr_off(void)
{
	if(emex64_read(EMEX64_MC + MC_KTRR_LOCKED))
	{
		pr_err("KTRR: locked before the kernel started, ktrr=off has no effect\n");
		emex64_ktrr = true;
		return;
	}

	emex64_write(EMEX64_MC + MC_KTRR_SIZE, 0);
	pr_warn("KTRR: off (ktrr=off), the kernel text is not protected\n");
}

static void ktrr_lock(void)
{
	/*
	 * locking makes it final until reset, and kernel code may
	 * then only run from inside it.
	 */
	phys_addr_t text = __pa_symbol(_text), text_end = __pa_symbol(_etext);
	unsigned long base = emex64_read(EMEX64_MC + MC_KTRR_BASE);
	unsigned long size = emex64_read(EMEX64_MC + MC_KTRR_SIZE);
	bool ours = base == text && size == text_end - text;

	if(emex64_read(EMEX64_MC + MC_KTRR_LOCKED))
	{
		if(ours)
		{
			/* very very oddd */
			pr_info("KTRR: already locked over the kernel text\n");
			return;
		}

		/* continueing would be unsecure and undefined behaviour */
		panic("KTRR: not locked over the kernel text, instead it is locked over %#lx-%#lx\n",  base, base + size);
	}

	if(!ours)
	{
		if(size)
		{
			/* fuck, we need to fix this */
			pr_warn("KTRR: region incorrectly configured, trying to fix up\n");
		}

		/* KTRR bounds fixup attempt */
		emex64_write(EMEX64_MC + MC_KTRR_BASE, text);
        emex64_write(EMEX64_MC + MC_KTRR_SIZE, text_end - text);
		if(emex64_read(EMEX64_MC + MC_KTRR_BASE) != text || 
           emex64_read(EMEX64_MC + MC_KTRR_SIZE) != (text_end - text))
        {
            panic("KTRR: hardware rejected bound fixup\n");
            return;
        }
	}

	emex64_write(EMEX64_MC + MC_KTRR_LOCKED, 1);
	if(!emex64_read(EMEX64_MC + MC_KTRR_LOCKED))
	{
		panic("KTRR: did not lock\n");
		return;
	}

	pr_info("KTRR: locked over the kernel text\n");
}

void mark_rodata_ro(void)
{
	/* can be turned off using boot args for now (later will require a debug kernel build) */
	if(emex64_ktrr)
	{
		ktrr_lock();
	}
	else
	{
		ktrr_off();
	}

	set_linear_prot((unsigned long)__start_rodata, (unsigned long)__init_begin, PAGE_KERNEL_RO);
	set_linear_prot((unsigned long)__init_begin, (unsigned long)__init_end, PAGE_KERNEL);
}

pgd_t *pgd_alloc(struct mm_struct *mm)
{
	pgd_t *pgd = (pgd_t *)__get_free_page(GFP_KERNEL);

	if(!pgd)
	{
		return NULL;
	}
	memset(pgd, 0, USER_PTRS_PER_PGD * sizeof(pgd_t));
	memcpy(pgd + USER_PTRS_PER_PGD, swapper_pg_dir + USER_PTRS_PER_PGD, (PTRS_PER_PGD - USER_PTRS_PER_PGD) * sizeof(pgd_t));
	return pgd;
}

static const pgprot_t protection_map[16] = {
	[VM_NONE]									= PAGE_NONE,
	[VM_READ]									= PAGE_READ,
	[VM_WRITE]									= PAGE_COPY,
	[VM_WRITE | VM_READ]						= PAGE_COPY,
	[VM_EXEC]									= PAGE_EXEC,
	[VM_EXEC | VM_READ]							= PAGE_READ_EXEC,
	[VM_EXEC | VM_WRITE]						= PAGE_READ_EXEC,
	[VM_EXEC | VM_WRITE | VM_READ]				= PAGE_READ_EXEC,
	[VM_SHARED]									= PAGE_NONE,
	[VM_SHARED | VM_READ]						= PAGE_READ,
	[VM_SHARED | VM_WRITE]						= PAGE_WRITEONLY,
	[VM_SHARED | VM_WRITE | VM_READ]			= PAGE_WRITE,
	[VM_SHARED | VM_EXEC]						= PAGE_EXEC,
	[VM_SHARED | VM_EXEC | VM_READ]				= PAGE_READ_EXEC,
	[VM_SHARED | VM_EXEC | VM_WRITE]			= PAGE_WRITE_EXEC,
	[VM_SHARED | VM_EXEC | VM_WRITE | VM_READ]	= PAGE_WRITE_EXEC
};
DECLARE_VM_GET_PAGE_PROT
