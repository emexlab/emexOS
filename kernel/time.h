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

#ifndef SNU_TIME_H
#define SNU_TIME_H

#include <stdint.h>

typedef struct {
    uint64_t seconds;
    uint64_t minutes;
    uint64_t hours;
    uint64_t day;
    uint64_t month;
    uint64_t year;
    uint64_t weekday;
} time_current_t;

void time_current_get(time_current_t *out);
void time_current_set(time_current_t *in);

#endif /* SNU_TIME_H */
