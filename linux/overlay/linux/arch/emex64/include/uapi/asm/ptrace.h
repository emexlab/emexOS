/* SPDX-License-Identifier: GPL-2.0 WITH Linux-syscall-note */

#ifndef _UAPI_ASM_EMEX64_PTRACE_H
#define _UAPI_ASM_EMEX64_PTRACE_H

#define PTRACE_SYSEMU				31
#define PTRACE_SYSEMU_SINGLESTEP	32

#ifndef __ASSEMBLER__

struct user_regs_struct {
	unsigned long r[10];
	unsigned long rr;
	unsigned long er[16];
	unsigned long sp;
	unsigned long fp;
	unsigned long cf;
	unsigned long pc;
};

struct user_fp_state {
	unsigned long fr[16];
	unsigned long fpc;
};

#endif /* __ASSEMBLER__ */

#endif /* _UAPI_ASM_EMEX64_PTRACE_H */
