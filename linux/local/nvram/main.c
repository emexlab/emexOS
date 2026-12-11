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
#include <stdlib.h>
#include <stdbool.h>
#include <stdint.h>
#include <unistd.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include "nvram.h"

/* inspired by apples command (WIP) */
int main(int argc, char *argv[])
{
    /* has to run as superuser for obvious reasons  */
    if(geteuid() != 0)
    {
        fprintf(stderr, "not running as super user");
        return 2;
    }

    if(argc < 2)
    {
        fprintf(stderr, "Usage: %s <variable>=[value]\n", argc > 0 ? argv[0] : "nvram");
        return 1;
    }

    /* now we open up the device */
    nvram_t nvram = nvram_open(NVRAM_DEVICE_PATH);
    if(nvram == NULL)
    {
        fprintf(stderr, "couldn't open nvram device: %s\n", strerror(errno));
        return 3;
    }

    char *arg = argv[1];
    char *separator = strchr((char *)arg, '=');
    if(separator == NULL)
    {
        char *variable = nvram_read_variable(nvram, argv[1]);
        printf("%s=%s\n", arg, variable);
        goto close;
    }

    const char *name = (const char *)arg;
    const char *value = separator + 1;
    *separator = '\0';

    if(!nvram_write_variable(nvram, name, value))
    {
        fprintf(stderr, "couldn't write variable: %s\n", strerror(errno));
        nvram_close(nvram);
        return 4;
    }

    if(!nvram_sync(nvram))
    {
        fprintf(stderr, "couldn't synchronize nvram device: %s\n", strerror(errno));
        nvram_close(nvram);
        return 4;
    }

close:
    if(!nvram_close(nvram))
    {
        fprintf(stderr, "couldn't close nvram device: %s\n", strerror(errno));
        return 3;
    }
    return 0;
}
