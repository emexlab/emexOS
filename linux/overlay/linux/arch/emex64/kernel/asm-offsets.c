/* SPDX-License-Identifier: GPL-2.0 */

#define COMPILE_OFFSETS

#include <linux/kbuild.h>
#include <linux/sched.h>
#include <asm/ptrace.h>
#include <asm/thread_info.h>

void asm_offsets(void);

void asm_offsets(void)
{
	OFFSET(TI_FLAGS, thread_info, flags);
	OFFSET(TI_CPU, thread_info, cpu);
	OFFSET(TI_KERNEL_SP, thread_info, kernel_sp);
	OFFSET(TI_USER_SP, thread_info, user_sp);
	OFFSET(TASK_TI, task_struct, thread_info);
	OFFSET(TASK_STACK, task_struct, stack);
	OFFSET(TASK_THREAD, task_struct, thread);
	BLANK();
	OFFSET(THREAD_SP, thread_struct, sp);
	OFFSET(THREAD_FP, thread_struct, fp);
	OFFSET(THREAD_S, thread_struct, s);
	OFFSET(THREAD_FREGS, thread_struct, fregs);
	OFFSET(THREAD_FPC, thread_struct, fpc);
	DEFINE(TASK_THREAD_PAC_IA, offsetof(struct task_struct, thread.pac_ia));
	BLANK();
	OFFSET(PT_R0, pt_regs, r);
	OFFSET(PT_RR, pt_regs, rr);
	OFFSET(PT_ER, pt_regs, er);
	OFFSET(PT_SP, pt_regs, sp);
	OFFSET(PT_FP, pt_regs, fp);
	OFFSET(PT_CF, pt_regs, cf);
	OFFSET(PT_EPC, pt_regs, epc);
	OFFSET(PT_STATUS, pt_regs, status);
	OFFSET(PT_CAUSE, pt_regs, cause);
	OFFSET(PT_TVAL, pt_regs, tval);
	OFFSET(PT_ORIG_RR, pt_regs, orig_rr);
	DEFINE(PT_SIZE, sizeof(struct pt_regs));
	BLANK();
	DEFINE(THREAD_SIZE_ASM, THREAD_SIZE);
}
