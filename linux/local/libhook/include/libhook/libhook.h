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

#ifndef LIBHOOK_H
#define LIBHOOK_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

/* main tools */
extern bool lh_hook(void **original_func, void *replacement_func);
extern bool lh_redirect(void *original_func, void *replacement_func);

#endif /* LIBHOOK_H */
