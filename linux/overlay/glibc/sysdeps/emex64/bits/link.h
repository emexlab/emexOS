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

#ifndef _LINK_H
#error "Never include <bits/link.h> directly, use <link.h> instead."
#endif /* _LINK_H */

/* registers for entry into PLT on emex64 linux */
typedef struct La_emex64_regs {
    unsigned long int lr_reg[6];
    double lr_fpreg[8];
    unsigned long int lr_ra;
    unsigned long int lr_sp;
    unsigned long int lr_fp;
} La_emex64_regs;

/* return values for calls from PLT on emex64.  */
typedef struct La_emex64_retval {
    unsigned long int lrv_rr;
    unsigned long int lrv_r0;
    double lrv_fr0;
    double lrv_fr1;
} La_emex64_retval;

__BEGIN_DECLS

extern ElfW(Addr) la_emex64_gnu_pltenter(ElfW(Sym) *__sym, unsigned int __ndx,
                                                           uintptr_t *__refcook,
                                                           uintptr_t *__defcook,
                                                           La_emex64_regs *__regs,
                                                           unsigned int *__flags,
                                                           const char *__symname,
                                                           long int *__framesizep);
extern unsigned int la_emex64_gnu_pltexit(ElfW(Sym) *__sym, unsigned int __ndx,
                                                            uintptr_t *__refcook,
                                                            uintptr_t *__defcook,
                                                            const La_emex64_regs *__inregs,
                                                            La_emex64_retval *__outregs,
                                                            const char *__symname);

__END_DECLS
