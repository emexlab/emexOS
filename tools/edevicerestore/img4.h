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

#ifndef EDEVICRESTORE_IMG4_H
#define EDEVICRESTORE_IMG4_H

#include <stddef.h>
#include <stdint.h>

uint8_t *edr_img4_stitch(const void *im4p, size_t im4p_size, const void *im4m, size_t im4m_size, size_t *img4_size);

#endif /* EDEVICRESTORE_IMG4_H */
