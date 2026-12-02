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

#define BLOCK   0x10000

ENTRY(memmove)
    mov	rr, r0
    mov	r3, BLOCK
    sub	r4, r0, r1
    cbltu   r4, r2, L(down)@pcrel

L(up):
    cbgeu   r3, r2, L(up_last)@pcrel
    movm    r0, r1, r3
    add	r0, r0, r3
    add	r1, r1, r3
    sub	r2, r2, r3
    b   L(up)@pcrel
L(up_last):
    movm    r0, r1, r2
    ret

L(down):
    add	r0, r0, r2
    add	r1, r1, r2
L(down_piece):
    cbgeu   r3, r2, L(down_last)@pcrel
    sub	r0, r0, r3
    sub	r1, r1, r3
    movm    r0, r1, r3
    sub	r2, r2, r3
    b   L(down_piece)@pcrel
L(down_last):
    sub	r0, r0, r2
    sub	r1, r1, r2
    movm    r0, r1, r2
    ret
END(memmove)

libc_hidden_builtin_def(memmove)
