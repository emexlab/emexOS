/* SPDX-License-Identifier: GPL-2.0 */

#include <linux/cpu.h>
#include <linux/entry-common.h>
#include <linux/pm.h>
#include <linux/random.h>
#include <linux/reboot.h>
#include <linux/sched.h>
#include <linux/sched/debug.h>
#include <linux/sched/task.h>
#include <linux/sched/task_stack.h>
#include <linux/uaccess.h>
#include <asm/csr.h>
#include <asm/emex64.h>
#include <asm/switch_to.h>

asmlinkage void ret_from_fork(void);
void emex64_fpu_save(struct thread_struct *t);
void emex64_fpu_restore(struct thread_struct *t);

void arch_cpu_idle(void)
{
	__asm__ __volatile__("hlt" ::: "memory");
}

static void emex64_power_off(void)
{
	emex64_write(EMEX64_PLATFORM, 0);
	for(;;)
	{
		__asm__ __volatile__("hlt");
	}
}

void machine_power_off(void)
{
	do_kernel_power_off();
	emex64_power_off();
}

void machine_halt(void)
{
	machine_power_off();
}

void machine_restart(char *cmd)
{
	do_kernel_restart(cmd);
	emex64_write(EMEX64_PLATFORM, 1);
	pr_emerg("emex64vm has no reset, powering off\n");
	emex64_power_off();
}

void (*pm_power_off)(void) = emex64_power_off;
EXPORT_SYMBOL(pm_power_off);

bool emex64_has_pac __ro_after_init;

static void emex64_pac_load(struct thread_struct *t)
{
	if(!emex64_has_pac)
	{
		return;
	}
	if(!emex64_pac_kernel())
	{
		csr_write(CR_IAKEY, t->pac_ia);
	}
	csr_write(CR_DAKEY, t->pac_da);
}

void emex64_pac_switch(struct task_struct *next)
{
	emex64_pac_load(&next->thread);
}

void emex64_pac_enable_cpu(void)
{
	if(emex64_has_pac)
	{
		csr_write(CR_PAC, PAC_USER | (emex64_pac_kernel() ? PAC_KERNEL : 0));
	}
}

#ifdef CONFIG_EMEX64_PAC_KERNEL
static __always_inline unsigned long regs_pac(unsigned long value, unsigned long modifier)
{
	value &= ~PAC_MASK;
	__asm__ __volatile__("pacia %0, %1" : "+r"(value) : "r"(modifier));
	return value >> 54;
}

static noinline unsigned long regs_signature(const struct pt_regs *regs)
{
	unsigned long m;

	m = regs_pac(regs->sp, regs->status) | (regs_pac(regs->status, regs->sp) << 10);
	m |= (unsigned long)regs << 20;
	return regs_pac(regs->epc, m) | (regs_pac(m, regs->epc) << 10);
}

void emex64_regs_sign(struct pt_regs *regs)
{
	regs->sig = regs_signature(regs);
}

asmlinkage void emex64_regs_auth(const struct pt_regs *regs)
{
	if(unlikely(regs->sig != regs_signature(regs)))
	{
		panic("saved context at %px was changed: epc %016lx status %016lx sp %016lx", regs, regs->epc, regs->status, regs->sp);
	}
}
#endif /* CONFIG_EMEX64_PAC_KERNEL */

void start_thread(struct pt_regs *regs, unsigned long pc, unsigned long sp)
{
	memset(regs, 0, sizeof(*regs));
	regs->epc = pc;
	regs->sp = sp;
	regs->status = STAT_TRAPS | STAT_PIE;
	regs->orig_rr = -1;
	emex64_regs_sign(regs);
	memset(current->thread.fregs, 0, sizeof(current->thread.fregs));
	current->thread.fpc = 0;
	emex64_fpu_restore(&current->thread);
	if(emex64_has_pac)
	{
		get_random_bytes(&current->thread.pac_ia, sizeof(current->thread.pac_ia));
		get_random_bytes(&current->thread.pac_da, sizeof(current->thread.pac_da));
		emex64_pac_load(&current->thread);
	}
}

void flush_thread(void)
{
}

int arch_dup_task_struct(struct task_struct *dst, struct task_struct *src)
{
	if(src == current)
	{
		emex64_fpu_save(&src->thread);
	}
	*dst = *src;
	return 0;
}

int copy_thread(struct task_struct *p, const struct kernel_clone_args *args)
{
	struct pt_regs *childregs = task_pt_regs(p);
	unsigned long *frame = (unsigned long *)childregs - 3;

	memset(p->thread.s, 0, sizeof(p->thread.s));
	if(unlikely(args->fn))
	{
		memset(childregs, 0, sizeof(*childregs));
		childregs->status = STAT_TRAPS | (1UL << STAT_PEL_SHIFT);
		childregs->orig_rr = -1;
		p->thread.s[0] = (unsigned long)args->fn;
		p->thread.s[1] = (unsigned long)args->fn_arg;
	}
	else
	{
		emex64_regs_auth(current_pt_regs());
		*childregs = *current_pt_regs();
		childregs->rr = 0;
		if(args->stack)
		{
			childregs->sp = args->stack;
		}
		if(args->flags & CLONE_SETTLS)
		{
			childregs->er[15] = args->tls;
		}
	}

	emex64_regs_sign(childregs);

	frame[0] = 0;
	frame[1] = 0;
	frame[2] = (unsigned long)ret_from_fork;
	p->thread.fp = (unsigned long)frame;
	p->thread.sp = (unsigned long)frame;
	return 0;
}

asmlinkage void emex64_ret_from_fork(struct task_struct *prev, struct pt_regs *regs, int (*fn)(void *), void *fn_arg)
{
	schedule_tail(prev);
	if(unlikely(fn))
	{
		fn(fn_arg);
	}
	syscall_exit_to_user_mode(regs);
}

unsigned long __get_wchan(struct task_struct *p)
{
	unsigned long fp = p->thread.fp;
	unsigned long low = (unsigned long)task_stack_page(p);
	unsigned long high = low + THREAD_SIZE;
	int depth = 0;

	while(fp >= low && fp + 24 <= high && depth++ < 16)
	{
		unsigned long pc = emex64_pac_strip(((unsigned long *)fp)[2]);

		if(!in_sched_functions(pc))
		{
			return pc;
		}
		fp = ((unsigned long *)fp)[1];
	}
	return 0;
}

unsigned long arch_align_stack(unsigned long sp)
{
	return sp & ~15UL;
}
