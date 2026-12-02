/* SPDX-License-Identifier: GPL-2.0 */

#ifndef _ASM_EMEX64_PTRACE_H
#define _ASM_EMEX64_PTRACE_H

#include <uapi/asm/ptrace.h>
#include <asm/csr.h>

#ifndef __ASSEMBLER__

struct pt_regs {
	unsigned long r[10];
	unsigned long rr;
	unsigned long er[16];
	unsigned long sp;
	unsigned long fp;
	unsigned long cf;
	unsigned long epc;
	unsigned long status;
	unsigned long cause;
	unsigned long tval;
	unsigned long orig_rr;
	unsigned long sig;
};

#ifdef CONFIG_EMEX64_PAC_KERNEL
void emex64_regs_sign(struct pt_regs *regs);
void emex64_regs_auth(const struct pt_regs *regs);
#else
static inline void emex64_regs_sign(struct pt_regs *regs) {}
static inline void emex64_regs_auth(const struct pt_regs *regs) {}
#endif /* CONFIG_EMEX64_PAC_KERNEL */

#define user_mode(regs)				(((regs)->status & STAT_PEL) == 0)
#define instruction_pointer(regs)	((regs)->epc)
#define profile_pc(regs)			instruction_pointer(regs)
#define user_stack_pointer(regs)	((regs)->sp)
#define current_pt_regs()			task_pt_regs(current)

static inline unsigned long regs_return_value(struct pt_regs *regs)
{
	return regs->rr;
}

static inline void regs_set_return_value(struct pt_regs *regs, unsigned long v)
{
	regs->rr = v;
}

static inline unsigned long kernel_stack_pointer(struct pt_regs *regs)
{
	return regs->sp;
}

static inline int regs_irqs_disabled(struct pt_regs *regs)
{
	return !(regs->status & STAT_PIE);
}

static inline void instruction_pointer_set(struct pt_regs *regs,
					   unsigned long val)
{
	emex64_regs_auth(regs);
	regs->epc = val;
	emex64_regs_sign(regs);
}

#define arch_has_single_step()		(1)
#define ARCH_HAS_USER_SINGLE_STEP_REPORT

static inline bool in_syscall(struct pt_regs const *regs)
{
	return regs->orig_rr != -1UL;
}

#endif /* __ASSEMBLER__ */

#endif /* _ASM_EMEX64_PTRACE_H */
