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

#include <setjmp.h>
#include <jmpbuf-offsets.h>
#include <stdint.h>
#include <unwind.h>
#include <sysdep.h>
#include <pointer_guard.h>

#define _JMPBUF_UNWINDS(jmpbuf, address, demangle)          ((void *) (address) < (void *) demangle((jmpbuf)[JB_SP]))
#define _JMPBUF_CFA_UNWINDS_ADJ(_jmpbuf, _context, _adj)    _JMPBUF_UNWINDS_ADJ(_jmpbuf, (void *) _Unwind_GetCFA(_context), _adj)

static inline uintptr_t __attribute__ ((unused)) _jmpbuf_sp(__jmp_buf regs)
{
    uintptr_t sp = regs[JB_SP];
    PTR_DEMANGLE(sp);
    return sp;
}

#define _JMPBUF_UNWINDS_ADJ(_jmpbuf, _address, _adj) ((uintptr_t) (_address) - (_adj) < _jmpbuf_sp(_jmpbuf) - (_adj))
#define __libc_unwind_longjmp(buf, val) __libc_longjmp(buf, val)
