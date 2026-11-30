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

#ifndef SNU_PMM_H
#define SNU_PMM_H

#include <stddef.h>
#include <stdint.h>

void pmm_bootstrap(void);

void *pmm_alloc(size_t size);
void pmm_free(void *ptr);
void pmm_reserve_range(uint64_t phys_start, uint64_t size);

#endif /* SNU_PMM_H */
