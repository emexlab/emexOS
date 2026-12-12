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

#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <stdint.h>
#include <unistd.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include "nvram.h"

#define NVRAM_CMD_RET_ERR_UNKNOWN_CMD   1
#define NVRAM_CMD_RET_ERR_SUPERUSER     2
#define NVRAM_CMD_RET_ERR_IO            3
#define NVRAM_CMD_RET_ERR_NO_SUCH_VAR   4

int nvprintf(const char *fmt,
             ...)
{
    va_list ap;
    va_start(ap, fmt);
    char buf[512];
    int cnt = vsnprintf(buf, sizeof(buf), fmt, ap);
    fprintf(stderr, "%s: %s\n", program_invocation_short_name, buf);
    va_end(ap);
    return cnt;
}

/* inspired by apples command (WIP) */
int main(int argc, char *argv[])
{
    /* has to run as superuser for obvious reasons  */
    if(geteuid() != 0)
    {
        nvprintf("Not running as super user");
        return NVRAM_CMD_RET_ERR_SUPERUSER;
    }

    if(argc < 2)
    {
        nvprintf(
            "(usage: no arguments specified)\n"
            "nvram name[=value] ...\n"
            "\tname=value set named variable\n"
            "\tname       print variable\n"
            "Note that arguments and options are executed in order."
        );
        return NVRAM_CMD_RET_ERR_UNKNOWN_CMD;
    }

    /* now we open up the device */
    nvram_t nvram = nvram_open(NVRAM_DEVICE_PATH);
    if(nvram == NULL)
    {
        nvprintf("Couldn't open nvram (%s)", strerror(errno));
        return NVRAM_CMD_RET_ERR_IO;
    }

    char *arg = argv[1];
    char *separator = strchr((char *)arg, '=');
    if(separator == NULL)
    {
        char *variable = nvram_read_variable(nvram, argv[1]);
        if(variable == NULL)
        {
            nvprintf("Error getting variable - '%s': data was not found", variable);
            return NVRAM_CMD_RET_ERR_NO_SUCH_VAR;
        }
        printf("%s=%s\n", arg, variable);
        goto close;
    }

    const char *name = (const char *)arg;
    const char *value = separator + 1;
    *separator = '\0';

    if(!nvram_write_variable(nvram, name, value))
    {
        nvprintf("Couldn't write variable (%s)", strerror(errno));
        nvram_close(nvram);
        return NVRAM_CMD_RET_ERR_IO;
    }

    if(!nvram_sync(nvram))
    {
        nvprintf("Couldn't synchronize nvram (%s)", strerror(errno));
        nvram_close(nvram);
        return NVRAM_CMD_RET_ERR_IO;
    }

close:
    if(!nvram_close(nvram))
    {
        nvprintf("Couldn't close nvram (%s)", strerror(errno));
        return NVRAM_CMD_RET_ERR_IO;
    }
    return 0;
}
