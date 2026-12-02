/* SPDX-License-Identifier: GPL-2.0 */

#ifndef _ASM_EMEX64_SWITCH_TO_H
#define _ASM_EMEX64_SWITCH_TO_H

struct task_struct;

extern struct task_struct *__switch_to(struct task_struct *prev, struct task_struct *next);
void emex64_pac_switch(struct task_struct *next);

#define switch_to(prev, next, last)		\
do {									\
	emex64_pac_switch(next);			\
	(last) = __switch_to(prev, next);	\
} while (0)

#endif /* _ASM_EMEX64_SWITCH_TO_H */
