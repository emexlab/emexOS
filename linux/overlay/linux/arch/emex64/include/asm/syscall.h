/* SPDX-License-Identifier: GPL-2.0 */

#ifndef _ASM_EMEX64_SYSCALL_H
#define _ASM_EMEX64_SYSCALL_H

#include <uapi/linux/audit.h>
#include <linux/err.h>
#include <linux/sched.h>

extern void * const sys_call_table[];

static inline int syscall_get_nr(struct task_struct *task, struct pt_regs *regs)
{
	return regs->orig_rr;
}

static inline void syscall_set_nr(struct task_struct *task, struct pt_regs *regs, int nr)
{
	regs->orig_rr = nr;
}

static inline void syscall_rollback(struct task_struct *task, struct pt_regs *regs)
{
	regs->rr = regs->orig_rr;
}

static inline long syscall_get_error(struct task_struct *task, struct pt_regs *regs)
{
	unsigned long error = regs->rr;
	return IS_ERR_VALUE(error) ? error : 0;
}

static inline long syscall_get_return_value(struct task_struct *task, struct pt_regs *regs)
{
	return regs->rr;
}

static inline void syscall_set_return_value(struct task_struct *task, struct pt_regs *regs, int error, long val)
{
	regs->rr = (long)error ?: val;
}

static inline void syscall_get_arguments(struct task_struct *task, struct pt_regs *regs, unsigned long *args)
{
	memcpy(args, regs->r, 6 * sizeof(args[0]));
}

static inline void syscall_set_arguments(struct task_struct *task, struct pt_regs *regs, const unsigned long *args)
{
	memcpy(regs->r, args, 6 * sizeof(regs->r[0]));
}

static inline int syscall_get_arch(struct task_struct *task)
{
	return AUDIT_ARCH_EMEX64;
}

static inline bool arch_syscall_is_vdso_sigreturn(struct pt_regs *regs)
{
	return false;
}

#endif /* _ASM_EMEX64_SYSCALL_H */
