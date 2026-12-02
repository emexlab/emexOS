/* SPDX-License-Identifier: GPL-2.0 */

#ifndef _ASM_EMEX64_CURRENT_H
#define _ASM_EMEX64_CURRENT_H

#ifndef __ASSEMBLER__

struct task_struct;

static __always_inline struct task_struct *get_current(void)
{
	struct task_struct *t;
	__asm__("mov %0, tp" : "=r"(t));
	return t;
}

#define current get_current()

register unsigned long current_stack_pointer __asm__("sp");

#endif /* !__ASSEMBLER__ */

#endif /* _ASM_EMEX64_CURRENT_H */
