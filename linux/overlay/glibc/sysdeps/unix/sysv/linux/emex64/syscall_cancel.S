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
#include <descr-const.h>

ENTRY(__syscall_cancel_arch)

    .globl __syscall_cancel_arch_start
__syscall_cancel_arch_start:
    ldd rr, [r0]
    and rr, rr, TCB_CANCELED_BITMASK
    bnz rr, L(cancel)@pcrel
    mov rr, r1
    mov r0, r2
    mov r1, r3
    mov r2, r4
    mov r3, r5
    ldq r4, [fp + 24]
    ldq r5, [fp + 32]
    svc

    .globl __syscall_cancel_arch_end
__syscall_cancel_arch_end:
    ret

L(cancel):
    b   __syscall_do_cancel@pcrel

END(__syscall_cancel_arch)
