/* SPDX-License-Identifier: GPL-2.0 */

#include <linux/extable.h>
#include <linux/mm.h>
#include <linux/perf_event.h>
#include <linux/sched/signal.h>
#include <linux/uaccess.h>
#include <asm/csr.h>

int fixup_exception(struct pt_regs *regs);
void __noreturn die(struct pt_regs *regs, const char *str);
void emex64_user_fault(struct pt_regs *regs, int sig, int si_code, void __user *addr);

static void no_context(struct pt_regs *regs, unsigned long addr)
{
	if(fixup_exception(regs))
	{
		return;
	}
	pr_alert("Unable to handle kernel %s at virtual address %016lx\n", addr < PAGE_SIZE ? "NULL pointer dereference" : "paging request", addr);
	die(regs, "Oops");
}

void do_page_fault(struct pt_regs *regs)
{
	unsigned long addr = regs->tval;
	unsigned long access = CAUSE_ACCESS(regs->cause);
	unsigned int flags = FAULT_FLAG_DEFAULT;
	struct mm_struct *mm = current->mm;
	struct vm_area_struct *vma;
	unsigned long vm_flags;
	int si_code = SEGV_MAPERR;
	vm_fault_t fault;

	if(unlikely(faulthandler_disabled() || !mm))
	{
		no_context(regs, addr);
		return;
	}
	if(!user_mode(regs) && addr >= TASK_SIZE)
	{
		no_context(regs, addr);
		return;
	}

	if(user_mode(regs))
	{
		flags |= FAULT_FLAG_USER;
	}
	if(access == ACCESS_WRITE)
	{
		flags |= FAULT_FLAG_WRITE;
		vm_flags = VM_WRITE;
	}
	else if (access == ACCESS_EXECUTE)
	{
		flags |= FAULT_FLAG_INSTRUCTION;
		vm_flags = VM_EXEC;
	}
	else
	{
		vm_flags = VM_READ | VM_WRITE | VM_EXEC;
	}

	perf_sw_event(PERF_COUNT_SW_PAGE_FAULTS, 1, regs, addr);
retry:
	vma = lock_mm_and_find_vma(mm, addr, regs);
	if(unlikely(!vma))
	{
		goto bad_area_nosemaphore;
	}

	if(!(vma->vm_flags & vm_flags))
	{
		si_code = SEGV_ACCERR;
		goto bad_area;
	}

	fault = handle_mm_fault(vma, addr, flags, regs);
	if(fault_signal_pending(fault, regs))
	{
		if(!user_mode(regs))
		{
			no_context(regs, addr);
		}
		return;
	}
	if(fault & VM_FAULT_COMPLETED)
	{
		return;
	}
	if(unlikely(fault & VM_FAULT_RETRY))
	{
		flags |= FAULT_FLAG_TRIED;
		goto retry;
	}
	mmap_read_unlock(mm);

	if(unlikely(fault & VM_FAULT_ERROR))
	{
		if(fault & VM_FAULT_OOM)
		{
			if(!user_mode(regs))
			{
				no_context(regs, addr);
				return;
			}
			pagefault_out_of_memory();
			return;
		}
		if(fault & (VM_FAULT_SIGBUS | VM_FAULT_HWPOISON | VM_FAULT_HWPOISON_LARGE))
		{
			if(!user_mode(regs))
			{
				no_context(regs, addr);
				return;
			}
			emex64_user_fault(regs, SIGBUS, BUS_ADRERR, (void __user *)addr);
			return;
		}
		BUG();
	}
	return;

bad_area:
	mmap_read_unlock(mm);
bad_area_nosemaphore:
	if(user_mode(regs))
	{
		emex64_user_fault(regs, SIGSEGV, si_code, (void __user *)addr);
		return;
	}
	no_context(regs, addr);
}
