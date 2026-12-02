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

#ifndef _LINUX_EMEX64_UCONTEXT_MACROS_H
#define _LINUX_EMEX64_UCONTEXT_MACROS_H

#include <sysdep.h>
#include "ucontext_i.h"

#define G(n)    (MCONTEXT_GREGS + 8 * (n))
#define F(n)    (MCONTEXT_FPREGS + 8 * (n))

#ifdef __emex64_fpu__
#define SAVE_FP(base)                               \
    stq [base + F(8)], fr8          ASM_LINE_SEP    \
    stq [base + F(9)], fr9          ASM_LINE_SEP    \
    stq [base + F(10)], fr10        ASM_LINE_SEP    \
    stq [base + F(11)], fr11        ASM_LINE_SEP    \
    stq [base + F(12)], fr12        ASM_LINE_SEP    \
    stq [base + F(13)], fr13        ASM_LINE_SEP    \
    stq [base + F(14)], fr14        ASM_LINE_SEP    \
    stq [base + F(15)], fr15        ASM_LINE_SEP    \
    mov er7, fpc                    ASM_LINE_SEP    \
    stq [base + F(16)], er7
#define RESTORE_FP(base)                            \
    ldq er7, [base + F(16)]         ASM_LINE_SEP    \
    mov fpc, er7                    ASM_LINE_SEP    \
    ldq fr0, [base + F(0)]          ASM_LINE_SEP    \
    ldq fr1, [base + F(1)]          ASM_LINE_SEP    \
    ldq fr2, [base + F(2)]          ASM_LINE_SEP    \
    ldq fr3, [base + F(3)]          ASM_LINE_SEP    \
    ldq fr4, [base + F(4)]          ASM_LINE_SEP    \
    ldq fr5, [base + F(5)]          ASM_LINE_SEP    \
    ldq fr6, [base + F(6)]          ASM_LINE_SEP    \
    ldq fr7, [base + F(7)]          ASM_LINE_SEP    \
    ldq fr8, [base + F(8)]          ASM_LINE_SEP    \
    ldq fr9, [base + F(9)]          ASM_LINE_SEP    \
    ldq fr10, [base + F(10)]        ASM_LINE_SEP    \
    ldq fr11, [base + F(11)]        ASM_LINE_SEP    \
    ldq fr12, [base + F(12)]        ASM_LINE_SEP    \
    ldq fr13, [base + F(13)]        ASM_LINE_SEP    \
    ldq fr14, [base + F(14)]        ASM_LINE_SEP    \
    ldq fr15, [base + F(15)]
#else
#define SAVE_FP(base)
#define RESTORE_FP(base)
#endif /* __emex64_fpu__ */

#define SAVE_CONTEXT(base)                          \
    stq [base + G(6)], r6           ASM_LINE_SEP    \
    stq [base + G(7)], r7           ASM_LINE_SEP    \
    stq [base + G(8)], r8           ASM_LINE_SEP    \
    stq [base + G(9)], r9           ASM_LINE_SEP    \
    stq [base + G(10)], 0           ASM_LINE_SEP    \
    stq [base + G(19)], er8         ASM_LINE_SEP    \
    stq [base + G(20)], er9         ASM_LINE_SEP    \
    stq [base + G(21)], er10        ASM_LINE_SEP    \
    stq [base + G(22)], er11        ASM_LINE_SEP    \
    stq [base + G(23)], er12        ASM_LINE_SEP    \
    stq [base + G(24)], er13        ASM_LINE_SEP    \
    stq [base + G(25)], er14        ASM_LINE_SEP    \
    stq [base + G(26)], er15        ASM_LINE_SEP    \
    add er7, fp, 16                 ASM_LINE_SEP    \
    stq [base + G(27)], er7         ASM_LINE_SEP    \
    ldq er7, [fp + 8]               ASM_LINE_SEP    \
    stq [base + G(28)], er7         ASM_LINE_SEP    \
    ldq er7, [fp + 16]              ASM_LINE_SEP    \
    stq [base + G(30)], er7         ASM_LINE_SEP    \
    SAVE_FP(base)

#define RESTORE_CONTEXT                             \
    RESTORE_FP(r0)                  ASM_LINE_SEP    \
    ldq r1, [r0 + G(1)]             ASM_LINE_SEP    \
    ldq r2, [r0 + G(2)]             ASM_LINE_SEP    \
    ldq r3, [r0 + G(3)]             ASM_LINE_SEP    \
    ldq r4, [r0 + G(4)]             ASM_LINE_SEP    \
    ldq r5, [r0 + G(5)]             ASM_LINE_SEP    \
    ldq r6, [r0 + G(6)]             ASM_LINE_SEP    \
    ldq r7, [r0 + G(7)]             ASM_LINE_SEP    \
    ldq r8, [r0 + G(8)]             ASM_LINE_SEP    \
    ldq r9, [r0 + G(9)]             ASM_LINE_SEP    \
    ldq rr, [r0 + G(10)]            ASM_LINE_SEP    \
    ldq er0, [r0 + G(11)]           ASM_LINE_SEP    \
    ldq er1, [r0 + G(12)]           ASM_LINE_SEP    \
    ldq er2, [r0 + G(13)]           ASM_LINE_SEP    \
    ldq er3, [r0 + G(14)]           ASM_LINE_SEP    \
    ldq er4, [r0 + G(15)]           ASM_LINE_SEP    \
    ldq er5, [r0 + G(16)]           ASM_LINE_SEP    \
    ldq er6, [r0 + G(17)]           ASM_LINE_SEP    \
    ldq er8, [r0 + G(19)]           ASM_LINE_SEP    \
    ldq er9, [r0 + G(20)]           ASM_LINE_SEP    \
    ldq er10, [r0 + G(21)]          ASM_LINE_SEP    \
    ldq er11, [r0 + G(22)]          ASM_LINE_SEP    \
    ldq er12, [r0 + G(23)]          ASM_LINE_SEP    \
    ldq er13, [r0 + G(24)]          ASM_LINE_SEP    \
    ldq er14, [r0 + G(25)]          ASM_LINE_SEP    \
    ldq sp, [r0 + G(27)]            ASM_LINE_SEP    \
    ldq fp, [r0 + G(28)]            ASM_LINE_SEP    \
    ldq er7, [r0 + G(30)]           ASM_LINE_SEP    \
    ldq r0, [r0 + G(0)]             ASM_LINE_SEP    \
    b   er7

#endif /* _LINUX_EMEX64_UCONTEXT_MACROS_H */
