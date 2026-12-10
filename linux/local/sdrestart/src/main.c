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

#include <stdio.h>
#include <unistd.h>
#include <systemd/sd-bus.h>

int main(int argc, char *argv[])
{
    /* first validate we are super user */
    if(geteuid() != 0 || getegid() != 0)
    {
        printf("error: has to be launched as super user\n");
        return 1;
    }

    /* need connection to systemd */
    sd_bus *bus = NULL;
    sd_bus_error error = SD_BUS_ERROR_NULL;

    int ret = sd_bus_open_system(&bus);
    if(ret < 0)
    {
        fprintf(stderr, "sdrestart: cannot establish connection to systemd's bus: %s\n", strerror(-ret));
        return 1;
    }

    /* bye bye, cya again */
    ret = sd_bus_call_method(bus, "org.freedesktop.systemd1", "/org/freedesktop/systemd1", "org.freedesktop.systemd1.Manager", "StartUnit", &error, NULL, "ss", "soft-reboot.target", "replace-irreversibly");
    if(ret < 0)
    {
        fprintf(stderr, "systemd said nuh uh: %s\n", error.message);
        sd_bus_error_free(&error);
        sd_bus_unref(bus);
        return 1;
    }

    sd_bus_unref(bus);
    return 0;
}
