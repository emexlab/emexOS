/* SPDX-License-Identifier: GPL-2.0 */

#ifndef _ASM_EMEX64_PERF_EVENT_H
#define _ASM_EMEX64_PERF_EVENT_H

#include <asm/csr.h>
#include <asm/ptrace.h>

#define perf_arch_fetch_caller_regs(regs, __ip) do {		\
	(regs)->epc = (__ip);									\
	(regs)->fp = (unsigned long)__builtin_frame_address(0);	\
	__asm__ __volatile__("mov %0, sp" : "=r"((regs)->sp));	\
	(regs)->status = 1UL << STAT_PEL_SHIFT;					\
} while(0)

#endif /* _ASM_EMEX64_PERF_EVENT_H */
