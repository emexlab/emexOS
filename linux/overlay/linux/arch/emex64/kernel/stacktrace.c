/* SPDX-License-Identifier: GPL-2.0 */

#include <linux/sched.h>
#include <linux/sched/task_stack.h>
#include <linux/stacktrace.h>

void arch_stack_walk(stack_trace_consume_fn consume_entry, void *cookie, struct task_struct *task, struct pt_regs *regs)
{
	unsigned long fp, low, high;
	int depth = 0;

	if(!task)
	{
		task = current;
	}
	low = (unsigned long)task_stack_page(task);
	high = low + THREAD_SIZE;

	if(regs)
	{
		if(!consume_entry(cookie, regs->epc))
		{
			return;
		}
		fp = regs->fp;
	}
	else if (task == current)
	{
		__asm__("mov %0, fp" : "=r"(fp));
	}
	else
	{
		fp = task->thread.fp;
	}

	while(fp >= low && fp + 24 <= high && depth++ < 64)
	{
		unsigned long pc = emex64_pac_strip(((unsigned long *)fp)[2]);
		if(!pc || !consume_entry(cookie, pc))
		{
			break;
		}
		fp = ((unsigned long *)fp)[1];
	}
}
