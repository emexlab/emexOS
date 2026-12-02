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

#define __ASSEMBLY__ 1
#include <entry.h>
#include <sysdep.h>

ENTRY(ENTRY_POINT)
    cfi_undefined(pc)
    mov r5, r0
    ldq r1, [sp]
    add r2, sp, 8
    mov r3, 0
    mov r4, 0
    and er0, sp, -16
    mov sp, er0
    sub sp, sp, 16
    stq [sp + 8], er0
    mov fp, 0
#ifdef PIC
    add r0, pc, L(wrap_main)@pcrel
#else
    mov r0, main
#endif
    bl __libc_start_main@plt
    hlt
END(ENTRY_POINT)

#ifdef PIC
L(wrap_main):
    b   main@plt
#endif

    .data
    .globl __data_start
__data_start:
    .weak data_start
    data_start = __data_start
