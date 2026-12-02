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

int __feupdateenv(const fenv_t *envp)
{
    unsigned long int raised = __emex64_get_fpc() & FE_ALL_EXCEPT;
    __emex64_set_fpc((envp == FE_DFL_ENV ? 0 : *envp) | raised);
    return 0;
}

libm_hidden_def(__feupdateenv)
weak_alias(__feupdateenv, feupdateenv)
libm_hidden_weak(feupdateenv)
