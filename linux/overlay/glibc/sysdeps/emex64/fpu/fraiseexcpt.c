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

#include <fenv_libc.h>

int __feraiseexcept(int excepts)
{
    __emex64_set_fpc(__emex64_get_fpc() | (excepts & FE_ALL_EXCEPT));
    return 0;
}

libm_hidden_def(__feraiseexcept)
weak_alias(__feraiseexcept, feraiseexcept)
libm_hidden_weak(feraiseexcept)
