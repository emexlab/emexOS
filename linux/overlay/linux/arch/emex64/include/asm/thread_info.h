/* SPDX-License-Identifier: GPL-2.0 */

#ifndef _ASM_EMEX64_THREAD_INFO_H
#define _ASM_EMEX64_THREAD_INFO_H

#include <asm/page.h>

#define THREAD_SIZE_ORDER	2
#define THREAD_SIZE			(PAGE_SIZE << THREAD_SIZE_ORDER)

#ifndef __ASSEMBLER__

struct thread_info {
	unsigned long flags;
	unsigned long syscall_work;
	int preempt_count;
	int cpu;
	unsigned long kernel_sp;
	unsigned long user_sp;
};

#define INIT_THREAD_INFO(tsk)				\
{											\
	.flags		= 0,						\
	.preempt_count	= INIT_PREEMPT_COUNT,	\
}

#endif /* __ASSEMBLER__ */

#define TIF_NOTIFY_RESUME		1
#define TIF_SIGPENDING			2
#define TIF_NEED_RESCHED		3
#define TIF_NEED_RESCHED_LAZY	4
#define TIF_NOTIFY_SIGNAL		5
#define TIF_UPROBE				6
#define TIF_RESTORE_SIGMASK		9
#define TIF_MEMDIE				10
#define TIF_POLLING_NRFLAG		11

#define _TIF_NOTIFY_RESUME		(1 << TIF_NOTIFY_RESUME)
#define _TIF_SIGPENDING			(1 << TIF_SIGPENDING)
#define _TIF_NEED_RESCHED		(1 << TIF_NEED_RESCHED)
#define _TIF_NEED_RESCHED_LAZY	(1 << TIF_NEED_RESCHED_LAZY)
#define _TIF_NOTIFY_SIGNAL		(1 << TIF_NOTIFY_SIGNAL)
#define _TIF_UPROBE				(1 << TIF_UPROBE)
#define _TIF_POLLING_NRFLAG		(1 << TIF_POLLING_NRFLAG)

#endif /* _ASM_EMEX64_THREAD_INFO_H */
