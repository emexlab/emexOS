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

ENTRY(__longjmp)
    ldq	r6, [r0 + 0]
    ldq	r7, [r0 + 8]
    ldq	r8, [r0 + 16]
    ldq	r9, [r0 + 24]
    ldq	er8, [r0 + 32]
    ldq	er9, [r0 + 40]
    ldq	er10, [r0 + 48]
    ldq	er11, [r0 + 56]
    ldq	er12, [r0 + 64]
    ldq	er13, [r0 + 72]
    ldq	er14, [r0 + 80]
#ifdef __emex64_fpu__
    ldq	fr8, [r0 + 88]
    ldq	fr9, [r0 + 96]
    ldq	fr10, [r0 + 104]
    ldq	fr11, [r0 + 112]
    ldq	fr12, [r0 + 120]
    ldq	fr13, [r0 + 128]
    ldq	fr14, [r0 + 136]
    ldq	fr15, [r0 + 144]
#endif /* __emex64_fpu__ */
    mov	rr, r1
    bnz	rr, L(nonzero)@pcrel
    mov	rr, 1
L(nonzero):
    ldq	er0, [r0 + 168]
    ldq	fp, [r0 + 160]
    ldq	sp, [r0 + 152]
    b er0
END(__longjmp)
