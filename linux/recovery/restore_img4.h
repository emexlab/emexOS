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

#ifndef RESTORE_IMG4_H
#define RESTORE_IMG4_H

#include <stddef.h>
#include <stdint.h>
#include <linux/emex64_img4.h>

int restore_img4_verify(const uint8_t *file, size_t size, const char type[4], const uint8_t pin[EMEX64_IM4M_DIGEST_SIZE], const struct emex64_img4_device *device);
int restore_system_metadata(const uint8_t *prefix, size_t pn, const uint8_t *tail, size_t tn, uint64_t raw, const uint8_t pin[64], const struct emex64_img4_device *device, size_t *im4p_start, uint8_t expected[64]);

#endif /* RESTORE_IMG4_H */
