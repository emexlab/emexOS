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

#ifndef _SYS_UCONTEXT_H
#define _SYS_UCONTEXT_H

#include <features.h>

#include <bits/types/sigset_t.h>
#include <bits/types/stack_t.h>

#ifdef __USE_MISC
#define NGREG      31
#define NFPREG     17

#define REG_R0      0
#define REG_RR      10
#define REG_ER0     11
#define REG_TP      26
#define REG_SP      27
#define REG_FP      28
#define REG_CF      29
#define REG_PC      30
#define REG_NARGS   6

typedef unsigned long int greg_t;
typedef greg_t gregset_t[NGREG];
typedef unsigned long int fpregset_t[NFPREG];

#endif /* __USE_MISC */

typedef struct {
    unsigned long int __gregs[31];
    unsigned long int __fpregs[17];
} mcontext_t;

typedef struct ucontext_t {
    unsigned long int __uc_flags;
    struct ucontext_t *uc_link;
    stack_t uc_stack;
    mcontext_t uc_mcontext;
    sigset_t uc_sigmask;
} ucontext_t;

#endif /* _SYS_UCONTEXT_H */
