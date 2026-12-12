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

static int nvprintf(const char *fmt,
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

/* lol I love creating this kind of symbols */
static _Noreturn void nvusage(const char *reason,
                              ...)
{
    char buf[512] = "no arguments specified";

    if(reason != NULL)
    {
        va_list ap;
        va_start(ap, reason);
        vsnprintf(buf, sizeof(buf), reason, ap);
        va_end(ap);
    }

    nvprintf(
        "(usage: %s)\n"
        "nvram name[=value] ...\n"
        "\t-d         delete the named variable(does not return error code)\n"
        "\t-r         delete the named variable(returns error code if any)\n"
        "\tname=value set named variable\n"
        "\tname       print variable\n"
        "Note that arguments and options are executed in order.", buf
    );

    exit(NVRAM_CMD_RET_ERR_UNKNOWN_CMD);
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
        nvusage(NULL);
    }

    /* now we open up the device */
    nvram_t nvram = nvram_open(NVRAM_DEVICE_PATH);
    if(nvram == NULL)
    {
        nvprintf("Couldn't open nvram (%s)", strerror(errno));
        return NVRAM_CMD_RET_ERR_IO;
    }

    bool needs_sync = false;

    for(int i = 1; i < argc; i++)
    {
        if(argv[i][0] == '-' && argv[i][1] != '\0')
        {
            for(size_t j = 1; argv[i][j] != '\0'; j++)
            {
                char opt = argv[i][j];
                switch(opt)
                {
                    case 'd':
                        if(argv[i][j + 1] != '\0')
                        {
                            nvusage("requires a variable name");
                        }
                        if(++i >= argc)
                        {
                            nvusage("missing name");
                        }
                        nvram_delete_variable(nvram, argv[i]);
                        needs_sync = true;
                        goto next_arg;
                    case 'r':
                        if(argv[i][j + 1] != '\0')
                        {
                            nvusage("requires a variable name");
                        }
                        if(++i >= argc)
                        {
                            nvusage("missing name");
                        }
                        if(!nvram_delete_variable(nvram, argv[i]))
                        {
                            nvprintf("Error deleting variable - '%s': %s", argv[i], errno == ENOENT ? "data was not found" : strerror(errno));
                            nvram_close(nvram);
                            return NVRAM_CMD_RET_ERR_NO_SUCH_VAR;
                        }
                        needs_sync = true;
                        goto next_arg;
                    default:
                        nvusage("no such option as -%c", opt);
                }
            }
        }
        else
        {
            char *separator = strchr(argv[i], '=');
            if(separator != NULL)
            {
                *separator = '\0';
                const char *name = argv[i];
                const char *value = separator + 1;

                if(!nvram_write_variable(nvram, name, value))
                {
                    nvprintf("Couldn't write variable (%s)", strerror(errno));
                    nvram_close(nvram);
                    return NVRAM_CMD_RET_ERR_IO;
                }

                needs_sync = true;
            }
            else
            {
                char *variable = nvram_read_variable(nvram, argv[i]);
                if(variable == NULL)
                {
                    nvprintf("Error getting variable - '%s': data was not found", argv[i]);
                    nvram_close(nvram);
                    return NVRAM_CMD_RET_ERR_NO_SUCH_VAR;
                }
                printf("%s\t%s\n", argv[i], variable);
                free(variable);
            }
        }
        next_arg:;
    }

    if(needs_sync && !nvram_sync(nvram))
    {
        nvprintf("Couldn't synchronize nvram (%s)", strerror(errno));
        nvram_close(nvram);
        return NVRAM_CMD_RET_ERR_IO;
    }

    if(!nvram_close(nvram))
    {
        nvprintf("Couldn't close nvram (%s)", strerror(errno));
        return NVRAM_CMD_RET_ERR_IO;
    }

    return 0;
}
