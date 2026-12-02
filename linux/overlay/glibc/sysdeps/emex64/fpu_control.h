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

#ifndef _FPU_CONTROL_H
#define _FPU_CONTROL_H

#define _FPU_RESERVED   0xfffffffffffffe0cUL
#define _FPU_DEFAULT    0x0
#define _FPU_IEEE       _FPU_DEFAULT

#define _FPU_RC_NEAREST 0x0
#define _FPU_RC_ZERO    0x1
#define _FPU_RC_DOWN    0x2
#define _FPU_RC_UP      0x3

typedef unsigned long int fpu_control_t;

#ifdef __emex64_fpu__
#define _FPU_GETCW(cw) __asm__ __volatile__("mov %0, fpc" : "=r" (cw))
#define _FPU_SETCW(cw) __asm__ __volatile__("mov fpc, %0" : : "r" (cw))
#else
#define _FPU_GETCW(cw) ((cw) = 0)
#define _FPU_SETCW(cw) ((void) (cw))
#endif /* __emex64_fpu__ */

extern fpu_control_t __fpu_control;

#endif /* _FPU_CONTROL_H */
