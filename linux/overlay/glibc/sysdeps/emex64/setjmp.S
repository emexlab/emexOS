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

#include <sysdep.h>

ENTRY(_setjmp)
    mov r1, 0
    b   HIDDEN_JUMPTARGET (__sigsetjmp)@pcrel
END(_setjmp)

ENTRY(setjmp)
    mov r1, 1
END(setjmp)

ENTRY(__sigsetjmp)
    stq [r0 + 0], r6
    stq [r0 + 8], r7
    stq [r0 + 16], r8
    stq [r0 + 24], r9
    stq [r0 + 32], er8
    stq [r0 + 40], er9
    stq [r0 + 48], er10
    stq [r0 + 56], er11
    stq [r0 + 64], er12
    stq [r0 + 72], er13
    stq [r0 + 80], er14
#ifdef __emex64_fpu__
    stq [r0 + 88], fr8
    stq [r0 + 96], fr9
    stq [r0 + 104], fr10
    stq [r0 + 112], fr11
    stq [r0 + 120], fr12
    stq [r0 + 128], fr13
    stq [r0 + 136], fr14
    stq [r0 + 144], fr15
#endif /* __emex64_fpu__ */
    add rr, fp, 16
    stq [r0 + 152], rr
    ldq rr, [fp + 8]
    stq [r0 + 160], rr
    ldq rr, [fp + 16]
    stq [r0 + 168], rr
#if !IS_IN (libc) && IS_IN (rtld)
    mov rr, 0
    ret
#else
    b   __sigjmp_save@pcrel
#endif /* !IS_IN (libc) && IS_IN (rtld) */
END(__sigsetjmp)

hidden_def(__sigsetjmp)
weak_alias(_setjmp, __GI__setjmp)
