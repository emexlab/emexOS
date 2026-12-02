/* SPDX-License-Identifier: GPL-2.0 */

#include <linux/elf.h>
#include <linux/ptrace.h>
#include <linux/regset.h>
#include <linux/sched.h>
#include <linux/sched/task_stack.h>
#include <linux/sched/signal.h>
#include <linux/uaccess.h>

extern void emex64_fpu_save(struct thread_struct *t);

enum emex64_regset {
	REGSET_GPR,
	REGSET_FPR
};

static int gpr_get(struct task_struct *target, const struct user_regset *regset, struct membuf to)
{
	struct pt_regs *regs = task_pt_regs(target);
	struct user_regs_struct u;

	memcpy(u.r, regs->r, sizeof(u.r));
	u.rr = regs->rr;
	memcpy(u.er, regs->er, sizeof(u.er));
	u.sp = regs->sp;
	u.fp = regs->fp;
	u.cf = regs->cf;
	u.pc = regs->epc;
	return membuf_write(&to, &u, sizeof(u));
}

static int gpr_set(struct task_struct *target, const struct user_regset *regset, unsigned int pos, unsigned int count, const void *kbuf, const void __user *ubuf)
{
	struct pt_regs *regs = task_pt_regs(target);
	struct user_regs_struct u;
	int ret;

	gpr_get(target, regset, (struct membuf){ .p = &u, .left = sizeof(u) });
	ret = user_regset_copyin(&pos, &count, &kbuf, &ubuf, &u, 0, sizeof(u));
	if(ret)
	{
		return ret;
	}
	emex64_regs_auth(regs);
	memcpy(regs->r, u.r, sizeof(regs->r));
	regs->rr = u.rr;
	memcpy(regs->er, u.er, sizeof(regs->er));
	regs->sp = u.sp;
	regs->fp = u.fp;
	regs->cf = u.cf;
	regs->epc = u.pc;
	emex64_regs_sign(regs);
	return 0;
}

static int fpr_get(struct task_struct *target, const struct user_regset *regset, struct membuf to)
{
	if(target == current)
	{
		emex64_fpu_save(&target->thread);
	}
	membuf_write(&to, target->thread.fregs, sizeof(target->thread.fregs));
	return membuf_store(&to, target->thread.fpc);
}

extern void emex64_fpu_restore(struct thread_struct *t);

static int fpr_set(struct task_struct *target, const struct user_regset *regset, unsigned int pos, unsigned int count, const void *kbuf, const void __user *ubuf)
{
	struct user_fp_state u;
	int ret;

	if(target == current)
	{
		emex64_fpu_save(&target->thread);
	}
	memcpy(u.fr, target->thread.fregs, sizeof(u.fr));
	u.fpc = target->thread.fpc;
	ret = user_regset_copyin(&pos, &count, &kbuf, &ubuf, &u, 0, sizeof(u));
	if(ret)
	{
		return ret;
	}
	memcpy(target->thread.fregs, u.fr, sizeof(target->thread.fregs));
	target->thread.fpc = u.fpc;
	if(target == current)
	{
		emex64_fpu_restore(&target->thread);
	}
	return 0;
}

static const struct user_regset emex64_regsets[] = {
	[REGSET_GPR] = {
		USER_REGSET_NOTE_TYPE(PRSTATUS),
		.n = ELF_NGREG,
		.size = sizeof(elf_greg_t),
		.align = sizeof(elf_greg_t),
		.regset_get = gpr_get,
		.set = gpr_set,
	},
	[REGSET_FPR] = {
		USER_REGSET_NOTE_TYPE(PRFPREG),
		.n = sizeof(struct user_fp_state) / sizeof(unsigned long),
		.size = sizeof(unsigned long),
		.align = sizeof(unsigned long),
		.regset_get = fpr_get,
		.set = fpr_set,
	},
};

static const struct user_regset_view emex64_view = {
	.name = "emex64",
	.e_machine = EM_EMEX64,
	.regsets = emex64_regsets,
	.n = ARRAY_SIZE(emex64_regsets),
};

const struct user_regset_view *task_user_regset_view(struct task_struct *task)
{
	return &emex64_view;
}

void user_enable_single_step(struct task_struct *child)
{
	struct pt_regs *regs = task_pt_regs(child);

	emex64_regs_auth(regs);
	regs->status |= STAT_STEP;
	emex64_regs_sign(regs);
	set_task_syscall_work(child, SYSCALL_EXIT_TRAP);
}

void user_disable_single_step(struct task_struct *child)
{
	struct pt_regs *regs = task_pt_regs(child);

	emex64_regs_auth(regs);
	regs->status &= ~STAT_STEP;
	emex64_regs_sign(regs);
	clear_task_syscall_work(child, SYSCALL_EXIT_TRAP);
}

void user_single_step_report(struct pt_regs *regs)
{
	force_sig_fault(SIGTRAP, TRAP_TRACE, (void __user *)regs->epc);
}

void ptrace_disable(struct task_struct *child)
{
	user_disable_single_step(child);
}

long arch_ptrace(struct task_struct *child, long request, unsigned long addr, unsigned long data)
{
	return ptrace_request(child, request, addr, data);
}
