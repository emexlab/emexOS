/* SPDX-License-Identifier: GPL-2.0 */

#include <linux/binfmts.h>
#include <linux/elf.h>
#include <linux/err.h>
#include <linux/mm.h>
#include <linux/slab.h>
#include <linux/vdso_datastore.h>
#include <asm/page.h>
#include <asm/vdso.h>
#include <vdso/datapage.h>

#define VVAR_SIZE	(VDSO_NR_PAGES << PAGE_SHIFT)

static unsigned long vdso_pages;

static int vdso_mremap(const struct vm_special_mapping *sm, struct vm_area_struct *new_vma)
{
	current->mm->context.vdso = (void *)new_vma->vm_start;
	return 0;
}

static struct vm_special_mapping vdso_mapping __ro_after_init = {
	.name	= "[vdso]",
	.mremap	= vdso_mremap,
};

static int __init vdso_init(void)
{
	struct page **pages;
	unsigned long pfn, i;

	if(memcmp(vdso_start, "\177ELF", 4))
	{
		panic("vDSO is not a valid ELF object!\n");
	}

	vdso_pages = (vdso_end - vdso_start) >> PAGE_SHIFT;
	pages = kcalloc(vdso_pages, sizeof(struct page *), GFP_KERNEL);
	if(!pages)
	{
		panic("vDSO: no memory for its page list\n");
	}

	pfn = PHYS_PFN(__pa_symbol(vdso_start));
	for(i = 0; i < vdso_pages; i++)
	{
		pages[i] = pfn_to_page(pfn + i);
	}
	vdso_mapping.pages = pages;
	return 0;
}

arch_initcall(vdso_init);

int arch_setup_additional_pages(struct linux_binprm *bprm, int uses_interp)
{
	struct mm_struct *mm = current->mm;
	unsigned long base, text_len = vdso_pages << PAGE_SHIFT;
	void *ret;

	BUILD_BUG_ON(VDSO_NR_PAGES != __VDSO_PAGES);

	if(mmap_write_lock_killable(mm))
	{
		return -EINTR;
	}

	base = get_unmapped_area(NULL, 0, VVAR_SIZE + text_len, 0, 0);
	if(IS_ERR_VALUE(base))
	{
		ret = ERR_PTR(base);
		goto fail;
	}

	ret = vdso_install_vvar_mapping(mm, base);
	if(IS_ERR(ret))
	{
		goto fail;
	}

	base += VVAR_SIZE;
	ret = _install_special_mapping(mm, base, text_len, VM_READ | VM_EXEC | VM_MAYREAD | VM_MAYWRITE | VM_MAYEXEC | VM_SEALED_SYSMAP, &vdso_mapping);
	if(IS_ERR(ret))
	{
		goto fail;
	}

	mm->context.vdso = (void *)base;
	mmap_write_unlock(mm);
	return 0;

fail:
	mm->context.vdso = NULL;
	mmap_write_unlock(mm);
	return PTR_ERR(ret);
}
