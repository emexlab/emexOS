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
#include <stdarg.h>
#include <stdint.h>
#include <sys/ucontext.h>

void __makecontext(ucontext_t *ucp,
                   void(*func)(void),
                   int argc,
                   ...)
{
    extern void __start_context(void) attribute_hidden;
    int nstack = argc > REG_NARGS ? argc - REG_NARGS : 0;
    uintptr_t top = ((uintptr_t) ucp->uc_stack.ss_sp + ucp->uc_stack.ss_size) & -16UL;
    uintptr_t sp_before = (top - 8 * (uintptr_t) (nstack + 1)) & -16UL;
    unsigned long int *sp = (unsigned long int *) sp_before;
    va_list ap;

    va_start(ap, argc);
    for(int i = 0; i < argc && i < REG_NARGS; i++)
    {
        ucp->uc_mcontext.__gregs[REG_R0 + i] = va_arg(ap, unsigned long int);
    }
    for(int i = 0; i < nstack; i++)
    {
        sp[1 + i] = va_arg(ap, unsigned long int);
    }
    va_end(ap);

    sp[0] = (uintptr_t) &__start_context;
    sp[-1] = 0;
    ucp->uc_mcontext.__gregs[REG_SP] = sp_before - 16;
    ucp->uc_mcontext.__gregs[REG_FP] = sp_before - 16;
    ucp->uc_mcontext.__gregs[REG_PC] = (uintptr_t) func;
    ucp->uc_mcontext.__gregs[6] = (uintptr_t) ucp->uc_link;
}

weak_alias(__makecontext, makecontext)
