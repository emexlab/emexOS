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

#define _GNU_SOURCE
#include <stdio.h>
#include <stddef.h>
#include <stdbool.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/param.h>
#include <errno.h>
#include <pthread.h>
#include <dlfcn.h>
#include <link.h>
#include <libhook/libhook.h>
#include <libhook/MobileSubstrate.h>

void MSHookFunction(void *symbol,
                    void *replace,
                    void **result)
{
    if(result == NULL)
    {
        lh_redirect(symbol, replace);
        return;
    }

    void *original = symbol;
    *result = lh_hook(&original, replace) ? original : NULL;
}
