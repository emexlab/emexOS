/* SPDX-License-Identifier: GPL-2.0 */

#ifndef _ASM_EMEX64_PROCESSOR_H
#define _ASM_EMEX64_PROCESSOR_H

#include <linux/compiler.h>
#include <linux/const.h>
#include <asm/csr.h>
#include <asm/ptrace.h>
#include <asm/vdso/processor.h>

#define TASK_SIZE			(_AC(1, UL) << 52)
#define TASK_SIZE_MAX		TASK_SIZE
#define STACK_TOP			TASK_SIZE
#define STACK_TOP_MAX		TASK_SIZE
#define TASK_UNMAPPED_BASE	PAGE_ALIGN(TASK_SIZE / 3)

#ifndef __ASSEMBLER__

struct task_struct;

struct thread_struct {
	unsigned long sp;
	unsigned long fp;
	unsigned long s[11];
	unsigned long fregs[16];
	unsigned long fpc;
	unsigned long pac_ia;
	unsigned long pac_da;
};

#define INIT_THREAD	{}


#define task_pt_regs(tsk) 	((struct pt_regs *)(task_stack_page(tsk) + THREAD_SIZE) - 1)

#define KSTK_EIP(tsk)		(task_pt_regs(tsk)->epc)
#define KSTK_ESP(tsk)		(task_pt_regs(tsk)->sp)

unsigned long __get_wchan(struct task_struct *p);

#define on_thread_stack() 	(!(((unsigned long)current->stack ^ current_stack_pointer) & ~(THREAD_SIZE - 1)))

void start_thread(struct pt_regs *regs, unsigned long pc, unsigned long sp);

extern bool emex64_has_pac;

static inline bool emex64_pac_kernel(void)
{
	return IS_ENABLED(CONFIG_EMEX64_PAC_KERNEL) && csr_read(CR_KPAC) != 0;
}
void emex64_pac_enable_cpu(void);

#define emex64_pac_strip(pc)	((pc) & ~PAC_MASK)

extern unsigned long boot_info_cores;

#endif /* __ASSEMBLER__ */

#endif /* _ASM_EMEX64_PROCESSOR_H */
