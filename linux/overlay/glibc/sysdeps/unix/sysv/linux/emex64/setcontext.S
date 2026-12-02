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

#include "ucontext-macros.h"

    .text
ENTRY(__setcontext)
L(setcontext):
    mov er7, r0
    add r1, r0, UCONTEXT_SIGMASK
    mov r0, SIG_SETMASK
    mov r2, 0
    mov r3, _NSIG8
    mov rr, __NR_rt_sigprocmask
    svc
    bnz rr, L(error)@pcrel
    mov r0, er7
    RESTORE_CONTEXT
L(error):
    mov r0, rr
    b   __syscall_error@pcrel
END(__setcontext)

weak_alias(__setcontext, setcontext)


ENTRY(__start_context)
    cfi_undefined (pc)
    bz  r6, L(exit)@pcrel
    mov r0, r6
    bl  L(setcontext)@pcrel
    mov r0, -1
    bl  HIDDEN_JUMPTARGET (exit)@pcrel
    hlt
L(exit):
    mov r0, 0
    bl  HIDDEN_JUMPTARGET (exit)@pcrel
    hlt
END(__start_context)
