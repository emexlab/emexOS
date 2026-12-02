/* SPDX-License-Identifier: GPL-2.0 */

#ifndef _ASM_EMEX64_SECCOMP_H
#define _ASM_EMEX64_SECCOMP_H

#include <asm/unistd.h>
#include <asm-generic/seccomp.h>
#include <uapi/linux/audit.h>

#define SECCOMP_ARCH_NATIVE		    AUDIT_ARCH_EMEX64
#define SECCOMP_ARCH_NATIVE_NR	    NR_syscalls
#define SECCOMP_ARCH_NATIVE_NAME	"emex64"

#endif /* _ASM_EMEX64_SECCOMP_H */
