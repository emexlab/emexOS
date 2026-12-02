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
#include <sys/prctl.h>

int __prctl(int option,
            ...)
{
    va_list arg;
    va_start(arg, option);
    unsigned long int arg2 = va_arg(arg, unsigned long int);
    unsigned long int arg3 = va_arg(arg, unsigned long int);
    unsigned long int arg4 = va_arg(arg, unsigned long int);
    unsigned long int arg5 = va_arg(arg, unsigned long int);
    va_end(arg);
    return INLINE_SYSCALL_CALL(prctl, option, arg2, arg3, arg4, arg5);
}

libc_hidden_def(__prctl)
weak_alias(__prctl, prctl)
