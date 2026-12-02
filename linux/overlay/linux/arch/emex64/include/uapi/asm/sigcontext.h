/* SPDX-License-Identifier: GPL-2.0 WITH Linux-syscall-note */

#ifndef _UAPI_ASM_EMEX64_SIGCONTEXT_H
#define _UAPI_ASM_EMEX64_SIGCONTEXT_H

#include <asm/ptrace.h>

struct sigcontext {
	struct user_regs_struct sc_regs;
	struct user_fp_state sc_fpregs;
};

#endif /* _UAPI_ASM_EMEX64_SIGCONTEXT_H */
