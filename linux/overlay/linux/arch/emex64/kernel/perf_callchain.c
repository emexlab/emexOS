/* SPDX-License-Identifier: GPL-2.0 */

#include <linux/perf_event.h>
#include <linux/stacktrace.h>
#include <linux/uaccess.h>
#include <asm/processor.h>

static bool callchain_entry(void *cookie, unsigned long pc)
{
	return perf_callchain_store(cookie, pc) == 0;
}

void perf_callchain_kernel(struct perf_callchain_entry_ctx *entry, struct pt_regs *regs)
{
	arch_stack_walk(callchain_entry, entry, NULL, regs);
}

void perf_callchain_user(struct perf_callchain_entry_ctx *entry, struct pt_regs *regs)
{
	unsigned long fp = regs->fp;

	perf_callchain_store(entry, regs->epc);
	while(entry->nr < entry->max_stack && fp && !(fp & 7))
	{
		unsigned long frame[2];

		if(!access_ok((void __user *)(fp + 8), sizeof(frame)) || __copy_from_user_inatomic(frame, (void __user *)(fp + 8), sizeof(frame)))
		{
			break;
		}
		if(!frame[1] || perf_callchain_store(entry, emex64_pac_strip(frame[1])))
		{
			break;
		}
		if(frame[0] <= fp)
		{
			break;
		}

		fp = frame[0];
	}
}
