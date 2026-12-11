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

#ifndef NVRAM_NVRAM_H
#define NVRAM_NVRAM_H

#include <stddef.h>
#include <stdbool.h>

#define NVRAM_DEVICE_PATH   "/dev/nvram"
#define NVRAM_SIG_COMMON    0x70
#define NVRAM_NAME_COMMON   "common"
#define NVRAM_BYTES         0x10000UL

#define NVRAM_HEADER_SIZE   16
#define NVRAM_VARTB_SIZE    (0x10000UL - NVRAM_HEADER_SIZE)

typedef struct nvram *nvram_t;

nvram_t nvram_open(const char *path);
bool nvram_close(nvram_t nvram);

/*
 * before closing, you have to sync
 * your changes.
 */
bool nvram_sync(const nvram_t nvram);

char *nvram_read_variable(nvram_t nvram, const char *variable_name);
bool nvram_write_variable(nvram_t nvram, const char *variable_name, const char *variable);
bool nvram_delete_variable(nvram_t nvram, const char *variable_name);

#endif /* NVRAM_NVRAM_H */
