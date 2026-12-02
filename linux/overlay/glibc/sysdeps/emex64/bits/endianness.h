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

#ifndef _BITS_ENDIANNESS_H
#define _BITS_ENDIANNESS_H

#ifndef _BITS_ENDIAN_H
#error "Never use <bits/endianness.h> directly, include <endian.h> instead."
#endif /* _BITS_ENDIAN_H */

/* emex64 is little endian */
#define __BYTE_ORDER __LITTLE_ENDIAN

#endif /* _BITS_ENDIANNESS_H */
