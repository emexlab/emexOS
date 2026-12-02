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

#ifndef _FENV_H
#error "Never use <bits/fenv.h> directly, include <fenv.h> instead."
#endif /* _FENV_H */

/*
 * who hates GNU for this bs too, GNU ur enum formatting sucks!
 * mr lemme call my variables "cum" and put macro defs in between
 * of enum defs, very maintainable (not), GNU wrote this bs so
 * you cannotttt maintain it..
 */
enum {
    FE_INVALID =    0x10,
    FE_DIVBYZERO =  0x20,
    FE_OVERFLOW =   0x40,
    FE_UNDERFLOW =  0x80,
    FE_INEXACT =    0x100
};

enum {
    FE_TONEAREST =  0x0,
    FE_TOWARDZERO = 0x1,
    FE_DOWNWARD =   0x2,
    FE_UPWARD =     0x3,
};

#define FE_INVALID FE_INVALID
#define FE_DIVBYZERO FE_DIVBYZERO
#define FE_OVERFLOW FE_OVERFLOW
#define FE_UNDERFLOW FE_UNDERFLOW
#define FE_INEXACT FE_INEXACT

#define FE_ALL_EXCEPT (FE_INEXACT | FE_DIVBYZERO | FE_UNDERFLOW | FE_OVERFLOW | FE_INVALID)

#define FE_TONEAREST FE_TONEAREST
#define FE_TOWARDZERO FE_TOWARDZERO
#define FE_DOWNWARD FE_DOWNWARD
#define FE_UPWARD FE_UPWARD

/* some floating pointer types, lemme just write them so I can forget them again  */
typedef unsigned long int fexcept_t;
typedef unsigned long int fenv_t;
#define FE_DFL_ENV  ((const fenv_t *) -1L)
#if __GLIBC_USE (IEC_60559_BFP_EXT_C23)
typedef unsigned long int femode_t;
#define FE_DFL_MODE	((const femode_t *) -1L)
#endif /* __GLIBC_USE */
