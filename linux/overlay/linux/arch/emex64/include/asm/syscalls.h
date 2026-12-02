/* SPDX-License-Identifier: GPL-2.0 */

#ifndef _ASM_EMEX64_SYSCALLS_H
#define _ASM_EMEX64_SYSCALLS_H

#include <linux/linkage.h>
#define sys_rt_sigreturn sys_rt_sigreturn
#include <asm-generic/syscalls.h>

asmlinkage long sys_mmap(unsigned long addr, unsigned long len, unsigned long prot, unsigned long flags, unsigned long fd, unsigned long off);
asmlinkage long sys_rt_sigreturn(void);

#endif /* _ASM_EMEX64_SYSCALLS_H */
