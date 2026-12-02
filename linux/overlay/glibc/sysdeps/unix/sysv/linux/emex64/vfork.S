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
ENTRY(__vfork)
    ldq er0, [fp + 16]
    ldq er1, [fp + 8]
    mov r0, 0x4111      /* CLONE_VM | CLONE_VFORK | SIGCHLD */
    mov r1, 0
    mov rr, __NR_clone
    svc
    stq [fp + 16], er0
    stq [fp + 8], er1
    cblt    rr, 0, L(error)@pcrel
    ret
L(error):
    mov r0, rr
    b   __syscall_error@pcrel
END(__vfork)

libc_hidden_def(__vfork)
weak_alias(__vfork, vfork)
strong_alias(__vfork, __libc_vfork)
