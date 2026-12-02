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

#ifndef _SYS_USER_H
#define _SYS_USER_H

struct user_regs_struct {
    unsigned long int r[10];
    unsigned long int rr;
    unsigned long int er[16];
    unsigned long int sp;
    unsigned long int fp;
    unsigned long int cf;
    unsigned long int pc;
};

struct user_fp_state {
    unsigned long int fr[16];
    unsigned long int fpc;
};

#endif /* _SYS_USER_H */
