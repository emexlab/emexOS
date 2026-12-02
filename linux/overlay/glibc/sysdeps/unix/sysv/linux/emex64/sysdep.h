/*
 * SPDX-License-Identifier: LicenseRef-EPSL-1.2
 *
 * Copyright (C) 2026 emexlab
 *
 * This file is part of emexOS.
 *
 * Licensed under the emexLabs Public Source License, version 1.2
 * (EPSL 1.2).
 *
 * Private use and modification are permitted under the license.
 * Redistribution of source or binaries, modified or unmodified,
 * requires prior written permission from emexLabs.
 *
 * External deployment is subject to the source-availability
 * requirements and other conditions of the license.
 *
 * Provided "AS IS", without warranty, to the extent permitted by law.
 *
 * See LICENSE for the full license terms.
 */

#ifndef _LINUX_EMEX64_SYSDEP_H
#define _LINUX_EMEX64_SYSDEP_H

#include <sysdeps/emex64/sysdep.h>
#include <sysdeps/unix/sysdep.h>
#include <sysdeps/unix/sysv/linux/sysdep.h>
#include <dl-sysdep.h>
#include <tls.h>

#undef SYS_ify
#define SYS_ify(syscall_name)	__NR_##syscall_name

#define VDSO_NAME   "LINUX_6.18"
#define VDSO_HASH   182951800

#define HAVE_CLOCK_GETRES64_VSYSCALL    "__vdso_clock_getres"
#define HAVE_CLOCK_GETTIME64_VSYSCALL   "__vdso_clock_gettime"
#define HAVE_GETTIMEOFDAY_VSYSCALL      "__vdso_gettimeofday"
#define HAVE_TIME_VSYSCALL              "__vdso_time"

#ifdef __ASSEMBLER__

#define DO_CALL(syscall_name)                       \
    mov rr, SYS_ify (syscall_name)	ASM_LINE_SEP    \
    svc

#undef PSEUDO
#define PSEUDO(name, syscall_name, args)            \
    .text                           ASM_LINE_SEP    \
    ENTRY(name)                     ASM_LINE_SEP    \
    DO_CALL(syscall_name)           ASM_LINE_SEP    \
    xor	er7, rr, 0x8000000000000000	ASM_LINE_SEP    \
    cblt    0x7ffffffffffff000, er7, L(syscall_error)@pcrel

#undef PSEUDO_END
#define PSEUDO_END(name)                            \
    SYSCALL_ERROR_HANDLER           ASM_LINE_SEP	\
    END(name)

#undef PSEUDO_NOERRNO
#define PSEUDO_NOERRNO(name, syscall_name, args)    \
    .text                           ASM_LINE_SEP    \
    ENTRY(name)                     ASM_LINE_SEP    \
    DO_CALL(syscall_name)

#undef PSEUDO_END_NOERRNO
#define PSEUDO_END_NOERRNO(name)                    \
    END(name)

#undef ret_NOERRNO
#define ret_NOERRNO ret

#undef PSEUDO_ERRVAL
#define PSEUDO_ERRVAL(name, syscall_name, args)                 \
    PSEUDO_NOERRNO(name, syscall_name, args)    ASM_LINE_SEP    \
    mov er7, 0                                  ASM_LINE_SEP    \
    sub rr, er7, rr

#undef PSEUDO_END_ERRVAL
#define PSEUDO_END_ERRVAL(name)                                 \
    END(name)

#undef ret_ERRVAL
#define ret_ERRVAL ret

#if IS_IN(libc)
#define SYSCALL_ERROR_HANDLER                                   \
L(syscall_error):                               ASM_LINE_SEP    \
    mov r0, rr                                  ASM_LINE_SEP    \
    b   __syscall_error@pcrel
#elif RTLD_PRIVATE_ERRNO
#define SYSCALL_ERROR_HANDLER                                   \
L(syscall_error):                               ASM_LINE_SEP    \
    add er7, pc, rtld_errno@pcrel               ASM_LINE_SEP    \
    mov r0, 0                                   ASM_LINE_SEP    \
    sub r0, r0, rr                              ASM_LINE_SEP    \
    std [er7], r0                               ASM_LINE_SEP    \
    mov rr, -1                                  ASM_LINE_SEP    \
    ret
#else
#define SYSCALL_ERROR_HANDLER                                   \
L(syscall_error):                               ASM_LINE_SEP    \
    ldq er7, [pc + errno@gottpoff]              ASM_LINE_SEP    \
    add er7, er7, er15                          ASM_LINE_SEP    \
    mov r0, 0                                   ASM_LINE_SEP    \
    sub r0, r0, rr                              ASM_LINE_SEP    \
    std [er7], r0                               ASM_LINE_SEP    \
    mov rr, -1                                  ASM_LINE_SEP    \
    ret
#endif /* IS_IN(libc) */

#else /* !__ASSEMBLER__ */

#define HAVE_CLONE3_WRAPPER 1

#define INTERNAL_SYSCALL(name, nr, args...)                     \
    internal_syscall##nr(SYS_ify(name), args)

#define INTERNAL_SYSCALL_NCS(number, nr, args...)               \
    internal_syscall##nr(number, args)

#define internal_syscall0(number, dummy...)                     \
({                                                              \
    register long int __rr asm ("rr") = (long int) (number);    \
    __asm__ volatile ("svc" : "+r" (__rr) : : "memory");        \
    __rr;                                                       \
})

#define internal_syscall1(number, arg0)                         \
({                                                              \
    long int _arg0 = (long int) (arg0);                         \
    register long int __rr asm ("rr") = (long int) (number);    \
    register long int __r0 asm ("r0") = _arg0;                  \
    __asm__ volatile ("svc" : "+r" (__rr) : "r" (__r0) : "memory"); \
    __rr;                                                       \
})

# define internal_syscall2(number, arg0, arg1)                  \
({                                                              \
    long int _arg0 = (long int) (arg0);                         \
    long int _arg1 = (long int) (arg1);                         \
    register long int __rr asm ("rr") = (long int) (number);    \
    register long int __r0 asm ("r0") = _arg0;                  \
    register long int __r1 asm ("r1") = _arg1;                  \
    __asm__ volatile ("svc" : "+r" (__rr) : "r" (__r0), "r" (__r1) : "memory");         \
    __rr;                                                       \
})

# define internal_syscall3(number, arg0, arg1, arg2)            \
({                                                              \
    long int _arg0 = (long int) (arg0);                         \
    long int _arg1 = (long int) (arg1);                         \
    long int _arg2 = (long int) (arg2);                         \
    register long int __rr asm ("rr") = (long int) (number);    \
    register long int __r0 asm ("r0") = _arg0;                  \
    register long int __r1 asm ("r1") = _arg1;                  \
    register long int __r2 asm ("r2") = _arg2;                  \
    __asm__ volatile ("svc" : "+r" (__rr)                       \
                    : "r" (__r0), "r" (__r1), "r" (__r2)        \
                    : "memory");                                \
    __rr;                                                       \
})

# define internal_syscall4(number, arg0, arg1, arg2, arg3)      \
({                                                              \
    long int _arg0 = (long int) (arg0);                         \
    long int _arg1 = (long int) (arg1);                         \
    long int _arg2 = (long int) (arg2);                         \
    long int _arg3 = (long int) (arg3);                         \
    register long int __rr asm ("rr") = (long int) (number);    \
    register long int __r0 asm ("r0") = _arg0;                  \
    register long int __r1 asm ("r1") = _arg1;                  \
    register long int __r2 asm ("r2") = _arg2;                  \
    register long int __r3 asm ("r3") = _arg3;                  \
    __asm__ volatile ("svc" : "+r" (__rr)                       \
                    : "r" (__r0), "r" (__r1), "r" (__r2),       \
                      "r" (__r3)                                \
                    : "memory");                                \
    __rr;                                                       \
})

# define internal_syscall5(number, arg0, arg1, arg2, arg3, arg4)\
({                                                              \
    long int _arg0 = (long int) (arg0);                         \
    long int _arg1 = (long int) (arg1);                         \
    long int _arg2 = (long int) (arg2);                         \
    long int _arg3 = (long int) (arg3);                         \
    long int _arg4 = (long int) (arg4);                         \
    register long int __rr asm ("rr") = (long int) (number);    \
    register long int __r0 asm ("r0") = _arg0;                  \
    register long int __r1 asm ("r1") = _arg1;                  \
    register long int __r2 asm ("r2") = _arg2;                  \
    register long int __r3 asm ("r3") = _arg3;                  \
    register long int __r4 asm ("r4") = _arg4;                  \
    __asm__ volatile ("svc" : "+r" (__rr)                       \
                    : "r" (__r0), "r" (__r1), "r" (__r2),       \
                      "r" (__r3), "r" (__r4)                    \
                    : "memory");                                \
    __rr;                                                       \
})

# define internal_syscall6(number, arg0, arg1, arg2, arg3, arg4, arg5)  \
({                                                                      \
    long int _arg0 = (long int) (arg0);                                 \
    long int _arg1 = (long int) (arg1);                                 \
	long int _arg2 = (long int) (arg2);                                 \
    long int _arg3 = (long int) (arg3);                                 \
    long int _arg4 = (long int) (arg4);                                 \
    long int _arg5 = (long int) (arg5);	                                \
    register long int __rr asm ("rr") = (long int) (number);            \
    register long int __r0 asm ("r0") = _arg0;                          \
    register long int __r1 asm ("r1") = _arg1;                          \
    register long int __r2 asm ("r2") = _arg2;                          \
    register long int __r3 asm ("r3") = _arg3;                          \
    register long int __r4 asm ("r4") = _arg4;                          \
    register long int __r5 asm ("r5") = _arg5;                          \
    __asm__ volatile ("svc" : "+r" (__rr)                               \
                     : "r" (__r0), "r" (__r1), "r" (__r2),              \
                      "r" (__r3), "r" (__r4), "r" (__r5)                \
                    : "memory");                                        \
    __rr;                                                               \
})

extern long int __syscall_error(long int neg_errno);

#endif /* ! __ASSEMBLER__ */

#endif /* _LINUX_EMEX64_SYSDEP_H */
