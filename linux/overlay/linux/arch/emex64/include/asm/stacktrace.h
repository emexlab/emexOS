/* SPDX-License-Identifier: GPL-2.0 */

#ifndef _ASM_EMEX64_STACKTRACE_H
#define _ASM_EMEX64_STACKTRACE_H

#include <asm/ptrace.h>

struct stackframe {
	unsigned long fp;
	unsigned long pc;
};

#endif /* _ASM_EMEX64_STACKTRACE_H */
