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
#include <stdarg.h>
#include <string.h>
#include <stdbool.h>
#include <unistd.h>
#include "log.h"

static int edr_vfprintf(FILE *stream,
                        const char *format,
                        va_list args)
{
    if(!isatty(fileno(stream)))
    {
        return vfprintf(stream, format, args);
    }

    size_t length = strlen(format);
    char *buffer = malloc(length * 12 + 1);

    if(buffer == NULL)
    {
        return vfprintf(stream, format, args);
    }

    const char *src = format;
    char *dst = buffer;

    while(*src)
    {
        if(*src != '%')
        {
            *dst++ = *src++;
            continue;
        }

        /* literal percentage sign */
        if(src[1] == '%')
        {
            *dst++ = *src++;
            *dst++ = *src++;
            continue;
        }

        const char *start = src++;

        /* find the conversion specifier */
        while(*src && !strchr("diouxXfFeEgGaAcspn", *src))
        {
            src++;
        }

        if(!*src)
        {
            free(buffer);
            return vfprintf(stream, format, args);
        }

        char conversion = *src++;

        size_t specifier_length = src - start;
        if(conversion == 'n')
        {
            free(buffer);
            return vfprintf(stream, format, args);
        }

        memcpy(dst, COLOR_BOLD, sizeof(COLOR_BOLD) - 1);
        dst += sizeof(COLOR_BOLD) - 1;

        memcpy(dst, start, specifier_length);
        dst += specifier_length;

        memcpy(dst, COLOR_UNBOLD, sizeof(COLOR_UNBOLD) - 1);
        dst += sizeof(COLOR_UNBOLD) - 1;
    }

    *dst = '\0';

    int result = vfprintf(stream, buffer, args);

    free(buffer);

    return result;
}

void edr_log(edr_log_level_t level, const char *format, ...)
{
    const char *color = "";
    FILE *stream = stdout;

    switch(level)
    {
        case EDR_LOG_INFO:
            color = COLOR_LIGHT_GRAY;
            break;

        case EDR_LOG_SUCCESS:
            color = COLOR_GREEN;
            break;

        case EDR_LOG_WARNING:
            color = COLOR_YELLOW;
            break;

        case EDR_LOG_ERROR:
            color = COLOR_RED COLOR_BOLD;
            stream = stderr;
            break;

        case EDR_LOG_DEBUG:
            color = COLOR_DIM;
            break;

        case EDR_LOG_HIGHLIGHT:
            color = COLOR_YELLOW COLOR_BOLD;
            break;
    }

    int colored = isatty(fileno(stream));
    if(colored)
    {
        fputs(color, stream);
    }

    if(level == EDR_LOG_ERROR)
    {
        if(colored)
        {
            fputs(COLOR_BOLD "ERROR: " COLOR_UNBOLD, stream);
        }
        else
        {
            fputs("ERROR: ", stream);
        }
    }

    va_list args;
    va_start(args, format);
    edr_vfprintf(stream, format, args);
    va_end(args);

    if(colored)
    {
        fputs(COLOR_RESET, stream);
    }

    fputc('\n', stream);
    fflush(stream);
}

void edr_log_progress(const char *title, double progress)
{
    if(progress < 0.0)
    {
        progress = 0.0;
    }

    if(progress > 100.0)
    {
        progress = 100.0;
    }

    int filled = (int)(progress / 2.0);
    char bar[51];

    for(int i = 0; i < 50; i++)
    {
        bar[i] = i < filled ? '=' : ' ';
    }

    bar[50] = '\0';

    printf("\r");

    if(isatty(fileno(stdout)))
    {
        if(title)
        {
            printf(COLOR_LIGHT_GRAY "%s [" COLOR_BOLD "%s" COLOR_UNBOLD "] " COLOR_BOLD "%5.1f%% " COLOR_RESET, title, bar, progress);
        }
        else
        {
            printf(COLOR_LIGHT_GRAY "[" COLOR_BOLD "%s" COLOR_UNBOLD "] " COLOR_BOLD "%5.1f%% " COLOR_RESET, bar, progress);
        }
    }
    else
    {
        if(title)
        {
            printf("%s [%s] %5.1f%% ", title, bar, progress);
        }
        else
        {
            printf("[%s] %5.1f%% ", bar, progress);
        }
    }

    fflush(stdout);
}
