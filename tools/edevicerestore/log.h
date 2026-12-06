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

#ifndef EDEVICRESTORE_LOG_H
#define EDEVICRESTORE_LOG_H

#include "color.h"

typedef enum {
    EDR_LOG_INFO,
    EDR_LOG_SUCCESS,
    EDR_LOG_WARNING,
    EDR_LOG_ERROR,
    EDR_LOG_DEBUG,
    EDR_LOG_HIGHLIGHT
} edr_log_level_t;

/*
 * doesn't it look sexy?
 * hehehe I know ;3
 */
void edr_log(edr_log_level_t level, const char *format, ...) __attribute__((format(printf, 2, 3)));
void edr_log_progress(const char *title, double progress);

#endif /* EDEVICRESTORE_LOG_H */
