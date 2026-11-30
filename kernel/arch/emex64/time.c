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

#include <stdint.h>
#include <arch/emex64/mmio.h>
#include <time.h>

void time_current_get(time_current_t *out)
{
    /*
     * both seconds have to match so the
     * other values cannot flip, kinda like
     * vsync just for the time. x3
     */
    uint64_t sec1, sec2;
    do {
        sec1 = mmio_read64(EMEX64_RTC_REG_SECONDS);
        out->minutes = mmio_read64(EMEX64_RTC_REG_MINUTES);
        out->hours = mmio_read64(EMEX64_RTC_REG_HOURS);
        out->day = mmio_read64(EMEX64_RTC_REG_DAY);
        out->month = mmio_read64(EMEX64_RTC_REG_MONTH);
        out->year = mmio_read64(EMEX64_RTC_REG_YEAR) + 2000;
        out->weekday = mmio_read64(EMEX64_RTC_REG_WEEKDAY);
        sec2 = mmio_read64(EMEX64_RTC_REG_SECONDS);
    } while (sec1 != sec2);
    out->seconds = sec2;
}

void time_current_set(time_current_t *in)
{
    mmio_write64(EMEX64_RTC_REG_SECONDS, in->seconds);
    mmio_write64(EMEX64_RTC_REG_MINUTES, in->minutes);
    mmio_write64(EMEX64_RTC_REG_HOURS, in->hours);
    mmio_write64(EMEX64_RTC_REG_DAY, in->day);
    mmio_write64(EMEX64_RTC_REG_MONTH, in->month);
    mmio_write64(EMEX64_RTC_REG_YEAR, in->year - 2000);
    mmio_write64(EMEX64_RTC_REG_WEEKDAY, in->weekday);
}
