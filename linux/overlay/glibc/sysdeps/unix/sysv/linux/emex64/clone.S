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
#define _ERRNO_H 1
#include <bits/errno.h>

    .text
ENTRY(__clone)
    bz  r0, L(invalid)@pcrel
    bz  r1, L(invalid)@pcrel
    mov er0, r0
    mov er1, r3
    and r1, r1, -16
    sub r1, r1, 16
    mov r0, r2
    ldq r2, [fp + 24]
    ldq r3, [fp + 32]
    ldq r4, [fp + 40]
    mov rr, __NR_clone
    svc
    cblt    rr, 0, L(error)@pcrel
    bz  rr, L(thread_start)@pcrel
    ret

L(invalid):
    mov rr, -EINVAL
L(error):
    mov r0, rr
    b   __syscall_error@pcrel
END(__clone)

ENTRY(__thread_start)
L(thread_start):
    cfi_undefined (pc)
    mov fp, 0
    mov r0, er1
    bl  er0
    mov r0, rr
    mov rr, __NR_exit
    svc
    hlt
END(__thread_start)

libc_hidden_def(__clone)
weak_alias(__clone, clone)
