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

#ifndef _EMEX64_BITS_SETJMP_H
#define _EMEX64_BITS_SETJMP_H

#if !defined(_SETJMP_H) && !defined(_PTHREAD_H)
#error "Never include <bits/setjmp.h> directly, use <setjmp.h> instead."
#endif

typedef long int __jmp_buf[22];

#endif /* _EMEX64_BITS_SETJMP_H */
