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

#define SA_RESTORER 0x04000000

extern void __default_rt_sa_restorer(void) attribute_hidden;

#define SET_SA_RESTORER(kact, act)                      \
    ({                                                  \
        (kact)->sa_restorer = __default_rt_sa_restorer; \
        (kact)->sa_flags |= SA_RESTORER;                \
    })

#define RESET_SA_RESTORER(act, kact)

#include <sysdeps/unix/sysv/linux/libc_sigaction.c>
