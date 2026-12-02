/* SPDX-License-Identifier: GPL-2.0 */

#include <linux/entry-common.h>
#include <linux/extable.h>
#include <linux/init.h>
#include <linux/irq.h>
#include <linux/kdebug.h>
#include <linux/kernel.h>
#include <linux/ratelimit.h>
#include <linux/sched.h>
#include <linux/sched/debug.h>
#include <linux/sched/signal.h>
#include <linux/sched/task_stack.h>
#include <linux/signal.h>
#include <linux/syscalls.h>
#include <linux/uaccess.h>
#include <asm/csr.h>
#include <asm/syscall.h>

void do_page_fault(struct pt_regs *regs);
void emex64_handle_irq(struct pt_regs *regs, unsigned int cause);

typedef long (*syscall_t)(unsigned long, unsigned long, unsigned long, unsigned long, unsigned long, unsigned long);

static void show_frames(struct task_struct *task, unsigned long fp)
{
	unsigned long low = (unsigned long)task_stack_page(task);
	unsigned long high = low + THREAD_SIZE;
	int depth = 0;

	pr_cont("Call trace:\n");
	while(fp >= low && fp + 24 <= high && depth++ < 32)
	{
		unsigned long pc = emex64_pac_strip(((unsigned long *)fp)[2]);
		pr_cont(" [<%016lx>] %pS\n", pc, (void *)pc);
		fp = ((unsigned long *)fp)[1];
	}
}

void show_stack(struct task_struct *task, unsigned long *sp, const char *loglvl)
{
	unsigned long fp;

	if(!task)
	{
		task = current;
	}
	if(task == current)
	{
		__asm__("mov %0, fp" : "=r"(fp));
	}
	else
	{
		fp = task->thread.fp;
	}
	show_frames(task, fp);
}

void show_regs(struct pt_regs *regs)
{
	int i;

	show_regs_print_info(KERN_DEFAULT);
	pr_info("pc %016lx sp %016lx fp %016lx status %lx cause %lx tval %lx\n", regs->epc, regs->sp, regs->fp, regs->status, regs->cause, regs->tval);
	pr_info("pc is at %pS\n", (void *)regs->epc);
	for(i = 0; i < 10; i += 2)
	{
		pr_info("r%d %016lx r%d %016lx\n", i, regs->r[i], i + 1, regs->r[i + 1]);
	}
	pr_info("rr %016lx cf %016lx\n", regs->rr, regs->cf);
	for(i = 0; i < 16; i += 2)
	{
		pr_info("er%d %016lx er%d %016lx\n", i, regs->er[i], i + 1, regs->er[i + 1]);
	}
	if(!user_mode(regs))
	{
		show_frames(current, regs->fp);
	}
}

static DEFINE_SPINLOCK(die_lock);

void __noreturn die(struct pt_regs *regs, const char *str)
{
	static int die_counter;
	unsigned long flags;

	oops_enter();
	spin_lock_irqsave(&die_lock, flags);
	console_verbose();
	bust_spinlocks(1);
	pr_emerg("%s [#%d]\n", str, ++die_counter);
	print_modules();
	show_regs(regs);
	bust_spinlocks(0);
	add_taint(TAINT_DIE, LOCKDEP_NOW_UNRELIABLE);
	spin_unlock_irqrestore(&die_lock, flags);
	oops_exit();
	if(in_interrupt())
	{
		panic("Fatal exception in interrupt");
	}
	if(panic_on_oops)
	{
		panic("Fatal exception");
	}
	make_task_dead(SIGSEGV);
}

int fixup_exception(struct pt_regs *regs)
{
	const struct exception_table_entry *e;

	e = search_exception_tables(regs->epc);
	if(!e)
	{
		return 0;
	}
	emex64_regs_auth(regs);
	regs->epc = e->fixup;
	emex64_regs_sign(regs);
	return 1;
}

int show_unhandled_signals;

static int user_debug;

static int __init user_debug_setup(char *str)
{
	return kstrtoint(str, 0, &user_debug) == 0;
}
__setup("user_debug=", user_debug_setup);

void emex64_user_fault(struct pt_regs *regs, int sig, int si_code, void __user *addr)
{
	struct task_struct *tsk = current;

	if((user_debug || (show_unhandled_signals && unhandled_signal(tsk, sig))) && printk_ratelimit())
	{
		pr_info("%s[%d]: unhandled signal %d code 0x%x at pc %lx, address %px, cause %lx\n", tsk->comm, task_pid_nr(tsk), sig, si_code, regs->epc, addr, regs->cause);
		show_regs(regs);
	}

	force_sig_fault(sig, si_code, addr);
}

static void do_exception(struct pt_regs *regs)
{
	unsigned long code = CAUSE_CODE(regs->cause);
	void __user *addr = (void __user *)regs->epc;
	int sig, si_code;

	switch(code)
	{
		case EXC_BAD_ACCESS:
			sig = SIGBUS;
			si_code = BUS_ADRERR;
			addr = (void __user *)regs->tval;
			break;
		case EXC_ARITHMETIC:
			sig = SIGFPE;
			si_code = FPE_INTDIV;
			break;
		case EXC_KTRR:
			sig = SIGSEGV;
			si_code = SEGV_ACCERR;
			addr = (void __user *)regs->tval;
			break;
		case EXC_PERMISSION:
			sig = SIGILL;
			si_code = ILL_PRVOPC;
			break;
		case EXC_PAC:
			sig = SIGILL;
			si_code = ILL_ILLOPN;
			break;
		case EXC_BRK:
			sig = SIGTRAP;
			si_code = TRAP_BRKPT;
			break;
		case EXC_STEP:
			sig = SIGTRAP;
			si_code = TRAP_TRACE;
			break;
		default:
			sig = SIGILL;
			si_code = ILL_ILLOPC;
			break;
	}

	if(user_mode(regs))
	{
		emex64_user_fault(regs, sig, si_code, addr);
		return;
	}
	if(fixup_exception(regs))
	{
		return;
	}

	/* handling serious exceptions that shall always panic */
	if(code == EXC_PAC)
	{
		/*
		 * pointer authentication failure's in kernel land
		 * shall under no condition be probeable.
		 */
		die(regs, "Oops - pointer authentication failure");
	}
	if(code == EXC_KTRR)
	{
		die(regs, CAUSE_ACCESS(regs->cause) == ACCESS_EXECUTE ? "Oops - KTRR: kernel code outside the kernel text" : "Oops - KTRR: write to the kernel text");
	}
	die(regs, "Oops - unexpected exception in the kernel");
}

static void do_syscall(struct pt_regs *regs)
{
	long nr = regs->rr;

	regs->orig_rr = nr;
	regs->rr = -ENOSYS;
	nr = syscall_enter_from_user_mode(regs, nr);
	if(nr >= 0 && nr < NR_syscalls)
	{
		syscall_t fn = (syscall_t)sys_call_table[nr];
		regs->rr = fn(regs->r[0], regs->r[1], regs->r[2], regs->r[3], regs->r[4], regs->r[5]);
	}
	syscall_exit_to_user_mode(regs);
}

asmlinkage void do_trap(struct pt_regs *regs)
{
	unsigned long cause = regs->cause;
	irqentry_state_t state;

	/* as the CPU saved it: nothing has run since that could have changed it */
	emex64_regs_sign(regs);

	if(cause & CAUSE_INTERRUPT)
	{
		state = irqentry_enter(regs);
		emex64_handle_irq(regs, CAUSE_CODE(cause));
		irqentry_exit(regs, state);
		return;
	}

	if(CAUSE_CODE(cause) == EXC_SVC)
	{
		if(!user_mode(regs))
		{
			die(regs, "svc in the kernel");
		}
		do_syscall(regs);
		return;
	}

	state = irqentry_enter(regs);
	if(!regs_irqs_disabled(regs))
	{
		local_irq_enable();
	}
	if(CAUSE_CODE(cause) == EXC_PAGE_FAULT)
	{
		do_page_fault(regs);
	}
	else
	{
		do_exception(regs);
	}

	local_irq_disable();
	irqentry_exit(regs, state);
}

void __init trap_init(void)
{
}
