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

#include <stdlib.h>
#include <stdint.h>
#include <errno.h>
#include <pthread.h>
#include <fcntl.h>
#include <unistd.h>
#include <string.h>
#include "nvram.h"

/* this will later be libnvram */

struct nvram_variable {
    char *name;
    char *value;
};

typedef struct nvram {
    /* main lock */
    pthread_mutex_t lock;

    /* main properties */
    int fd;
    uint8_t content[NVRAM_BYTES];

    /* variable table */
    size_t count;
    struct nvram_variable *table;
} *nvram_t;

/*===----------------------------------------------------------------------===
 * Private NVRAM helpers
 *===----------------------------------------------------------------------===*/

static uint8_t nvram_checksum(const uint8_t header[NVRAM_HEADER_SIZE])
{
    unsigned sum = header[0];
    for(int i = 2; i < NVRAM_HEADER_SIZE; i++)
    {
        sum += header[i];
        sum = (sum & 0xFF) + (sum >> 8);
    }
    return (uint8_t)sum;
}

static int is_common(const uint8_t *h)
{
    static const char name[12] = NVRAM_NAME_COMMON;
    if(h[0] != NVRAM_SIG_COMMON)
    {
        return 0;
    }
    for(int i = 0; i < 12; i++)
    {
        if(h[4 + i] != (uint8_t)name[i])
        {
            return 0;
        }
    }
    return 1;
}

static int nvram_common(const uint8_t *nvram,
                        size_t size,
                        size_t *offset,
                        size_t *length)
{
    size_t at = 0;

    while(size - at >= NVRAM_HEADER_SIZE)
    {
        const uint8_t *h = nvram + at;
        size_t blocks = ((size_t)h[2] << 8) | h[3];
        size_t bytes = blocks * NVRAM_HEADER_SIZE;
        if(blocks == 0 || bytes > size - at || h[1] != nvram_checksum(h))
        {
            return -1;
        }
        if(is_common(h))
        {
            *offset = at + NVRAM_HEADER_SIZE;
            *length = bytes - NVRAM_HEADER_SIZE;
            return 0;
        }
        at += bytes;
    }
    return -1;
}

/*===----------------------------------------------------------------------===
 * NVRAM Open/Close
 *===----------------------------------------------------------------------===*/

nvram_t nvram_open(const char *path)
{
    nvram_t nvram = calloc(1, sizeof(struct nvram));
    if(nvram == NULL)
    {
        errno = ENOMEM;
        return NULL;
    }

    /* now we open up the device */
    nvram->fd = open(path, O_RDWR);
    if(nvram->fd < 0)
    {
        /* errno set by calle */
        free(nvram);
        return NULL;
    }

    if(pthread_mutex_init(&nvram->lock, NULL) != 0)
    {
        /* errno set by calle */
        free(nvram);
        return NULL;
    }

    if(pthread_mutex_lock(&nvram->lock) != 0)
    {
        /* errno set by calle */
        pthread_mutex_destroy(&nvram->lock);
        free(nvram);
        return NULL;
    }

    /* check if nvram is initialized */
    if(read(nvram->fd, nvram->content, sizeof(nvram->content)) != (ssize_t)sizeof(nvram->content))
    {
        pthread_mutex_unlock(&nvram->lock);
        pthread_mutex_destroy(&nvram->lock);
        free(nvram);
        errno = EIO;
        return false;
    }

    /* bootstrap if needed */
    uint64_t bytes = *((uint64_t*)nvram->content);
    size_t offset, length;
    if(nvram_common(nvram->content, bytes, &offset, &length) == 0)
    {
        /* already bootstrapped */
        pthread_mutex_unlock(&nvram->lock);
        return nvram;
    }

    /* needs bootstrapping */
    const size_t blocks = NVRAM_BYTES / 16;
    nvram->content[0] = 0x70;
    nvram->content[2] = (uint8_t)(blocks >> 8);
    nvram->content[3] = (uint8_t)blocks;
    memcpy(nvram->content + 4, NVRAM_NAME_COMMON, 6);
    nvram->content[1] = nvram_checksum(nvram->content);

    pthread_mutex_unlock(&nvram->lock);
    return nvram;
}

bool nvram_close(nvram_t nvram)
{
    if(nvram == NULL)
    {
        errno = EINVAL;
        return false;
    }

    if(close(nvram->fd) != 0)
    {
        /* errno set by calle */
        return false;
    }

    pthread_mutex_destroy(&nvram->lock);
    free(nvram);
    return true;
}

/*===----------------------------------------------------------------------===
 * NVRAM Table Helper
 *===----------------------------------------------------------------------===*/

/* nvram must be locked */
static void nvram_table_destroy(nvram_t nvram)
{
    for(size_t i = 0; i < nvram->count; i++)
    {
        free(nvram->table[i].name);
        free(nvram->table[i].value);
    }

    free(nvram->table);

    nvram->table = NULL;
    nvram->count = 0;
}

/* nvram must be locked */
static bool nvram_table_init(nvram_t nvram)
{
    if(nvram == NULL)
    {
        errno = EINVAL;
        return false;
    }

    if(nvram->table != NULL)
    {
        return true;
    }

    char *nvram_content = (char*)(nvram->content + NVRAM_HEADER_SIZE);

    /* counting variables */
    size_t var_count = 0;
    char *nvram_content_cursor = nvram_content;
    char *nvram_content_cursor_end = nvram_content + NVRAM_VARTB_SIZE;
    for(;;)
    {
        /* how long is current variable */
        char *nvram_content_cursor_prior = nvram_content_cursor;
        for(; nvram_content_cursor_end != nvram_content_cursor && *nvram_content_cursor != '\0'; nvram_content_cursor++) {}
        size_t var_size = (size_t)(nvram_content_cursor - nvram_content_cursor_prior);
        if(var_size == 0)
        {
            /* end of the list */
            break;
        }

        var_count++;
        nvram_content_cursor++;
    }

    /* now allocating the table */
    nvram->table = calloc(var_count ? var_count : 1, sizeof(struct nvram_variable));
    if(nvram->table == NULL)
    {
        errno = ENOMEM;
        return false;
    }
    nvram->count = var_count;

    /* now populating the table */
    nvram_content_cursor = nvram_content;   /* reset just the cursor */
    for(size_t var_index = 0; var_index < var_count; var_index++)
    {
        /* how long is current variable, since that was never stored */
        char *nvram_content_cursor_prior = nvram_content_cursor;
        for(; nvram_content_cursor_end != nvram_content_cursor && *nvram_content_cursor != '\0'; nvram_content_cursor++) {}
        size_t var_size = (size_t)(nvram_content_cursor - nvram_content_cursor_prior);
        if(var_size == 0)
        {
            /* end of the list */
            break;
        }

        var_count++;
        nvram_content_cursor++;

        /* find variable components */
        char *separator = strchr((char *)nvram_content_cursor_prior, '=');
        if(separator == NULL)
        {
            /* malformed variable */
            goto fail;
        }

        const char *name = (const char *)nvram_content_cursor_prior;
        size_t name_size = separator - name;
        const char *value = separator + 1;
        size_t value_size = strlen(value);

        /* copying name and value */
        nvram->table[var_index].name = malloc(name_size + 1);
        nvram->table[var_index].value = malloc(value_size + 1);
        if(nvram->table[var_index].name == NULL ||
           nvram->table[var_index].value == NULL)
        {
            errno = ENOMEM;
            goto fail;
        }

        memcpy(nvram->table[var_index].name, name, name_size);
        nvram->table[var_index].name[name_size] = '\0';
        memcpy(nvram->table[var_index].value, value, value_size);
        nvram->table[var_index].value[value_size] = '\0';
    }

    return true;
fail:
    nvram_table_destroy(nvram);
    return false;
}

/* nvram must be locked */
static bool nvram_table_set(nvram_t nvram,
                            const char *name,
                            const char *value)
{
    if(name == NULL || value == NULL || name[0] == '\0' || strchr(name, '=') != NULL)
    {
        errno = EINVAL;
        return false;
    }

    /* check if variable already exists */
    for(size_t i = 0; i < nvram->count; i++)
    {
        if(strcmp(nvram->table[i].name, name) == 0)
        {
            char *new_value = strdup(value);
            if(new_value == NULL)
            {
                return false;
            }

            free(nvram->table[i].value);
            nvram->table[i].value = new_value;

            return true;
        }
    }

    /* prepare new variable */
    char *new_name = strdup(name);
    char *new_value = strdup(value);
    if(new_name == NULL || new_value == NULL)
    {
        free(new_name);
        free(new_value);
        errno = ENOMEM;
        return false;
    }

    /* expand variable table */
    struct nvram_variable *table = realloc(nvram->table, (nvram->count + 1) * sizeof(struct nvram_variable));
    if(table == NULL)
    {
        free(new_name);
        free(new_value);
        errno = ENOMEM;
        return false;
    }
    nvram->table = table;

    /* insert variable */
    nvram->table[nvram->count].name = new_name;
    nvram->table[nvram->count].value = new_value;
    nvram->count++;

    return true;
}

/* nvram must be locked */
static bool nvram_table_remove(nvram_t nvram,
                               const char *name)
{
    if(name == NULL)
    {
        errno = EINVAL;
        return false;
    }

    for(size_t i = 0; i < nvram->count; i++)
    {
        if(strcmp(nvram->table[i].name, name) != 0)
        {
            continue;
        }

        /* release variable */
        free(nvram->table[i].name);
        free(nvram->table[i].value);

        /* shift remaining variables */
        memmove(&nvram->table[i], &nvram->table[i + 1], (nvram->count - i - 1) * sizeof(struct nvram_variable));

        nvram->count--;

        nvram->table[nvram->count].name = NULL;
        nvram->table[nvram->count].value = NULL;

        return true;
    }

    errno = ENOENT;
    return false;
}

/* nvram must be locked */
static bool nvram_table_flush(nvram_t nvram)
{
    /* nothing to serialize if not initialized */
    if(nvram->table == NULL)
    {
        return true;
    }

    size_t offset, length;
    if(nvram_common(nvram->content, sizeof(nvram->content), &offset, &length) != 0 || length == 0)
    {
        errno = EINVAL;
        return false;
    }

    /* reserve one byte for the end of the list */
    size_t remaining = length - 1;
    for(size_t i = 0; i < nvram->count; i++)
    {
        size_t name_size = strlen(nvram->table[i].name);
        size_t value_size = strlen(nvram->table[i].value);
        if(remaining < 2 || name_size > remaining - 2 || value_size > remaining - 2 - name_size)
        {
            errno = ENOSPC;
            return false;
        }
        remaining -= name_size + value_size + 2;
    }

    char *cursor = (char *)(nvram->content + offset);

    /* clear previous variable content */
    memset(cursor, 0, length);

    /* serialize variables */
    for(size_t i = 0; i < nvram->count; i++)
    {
        const char *name = nvram->table[i].name;
        const char *value = nvram->table[i].value;

        size_t name_size = strlen(name);
        size_t value_size = strlen(value);

        memcpy(cursor, name, name_size);
        cursor += name_size;

        *cursor++ = '=';
        memcpy(cursor, value, value_size);
        cursor += value_size;
        *cursor++ = '\0';
    }

    /* end of the variable list */
    *cursor = '\0';

    return true;
}

/*===----------------------------------------------------------------------===
 * NVRAM Synchronization
 *===----------------------------------------------------------------------===*/

bool nvram_sync(const nvram_t nvram)
{
    if(nvram == NULL)
    {
        errno = EINVAL;
        return false;
    }

    /* no concurrent writes */
    if(pthread_mutex_lock(&nvram->lock) != 0)
    {
        /* errno set by calle */
        return NULL;
    }

    /* flushing it back */
    if(!nvram_table_flush(nvram))
    {
        /* errno set by calle (I think atleast xD) */
        pthread_mutex_unlock(&nvram->lock);
        return false;
    }

    /* write the raw content back to nvram */
    ssize_t written = pwrite(nvram->fd, nvram->content, sizeof(nvram->content), 0);
    if(written != (ssize_t)sizeof(nvram->content))
    {
        if(written >= 0)
        {
            errno = EIO;
        }

        pthread_mutex_unlock(&nvram->lock);
        return false;
    }

    pthread_mutex_unlock(&nvram->lock);

    return true;
}

/*===----------------------------------------------------------------------===
 * NVRAM Variable Read/Write
 *===----------------------------------------------------------------------===*/

char *nvram_read_variable(nvram_t nvram,
                          const char *variable_name)
{
    if(nvram == NULL)
    {
        errno = EINVAL;
        return NULL;
    }

    /* no concurrent writes */
    if(pthread_mutex_lock(&nvram->lock) != 0)
    {
        /* errno set by calle */
        return NULL;
    }

    if(!nvram_table_init(nvram))
    {
        /* errno set by calle */
        pthread_mutex_unlock(&nvram->lock);
        return NULL;
    }

    /* now reading! */
    for(size_t var_index = 0; var_index < nvram->count; var_index++)
    {
        if(strcmp(nvram->table[var_index].name, variable_name) == 0)
        {
            char *duped = strdup(nvram->table[var_index].value);
            pthread_mutex_unlock(&nvram->lock);
            return duped;
        }
    }

    pthread_mutex_unlock(&nvram->lock);

    return NULL;
}

bool nvram_write_variable(nvram_t nvram,
                          const char *variable_name,
                          const char *variable)
{
    if(nvram == NULL)
    {
        errno = EINVAL;
        return false;
    }

    /* no concurrent writes */
    if(pthread_mutex_lock(&nvram->lock) != 0)
    {
        /* errno set by calle */
        return false;
    }


    if(!nvram_table_init(nvram))
    {
        /* errno set by calle */
        pthread_mutex_unlock(&nvram->lock);
        return false;
    }

    /* now writing! */
    if(!nvram_table_set(nvram, variable_name, variable))
    {
        /* errno set by calle */
        pthread_mutex_unlock(&nvram->lock);
        return false;
    }

    pthread_mutex_unlock(&nvram->lock);

    return true;
}

bool nvram_delete_variable(nvram_t nvram,
                           const char *variable_name)
{
    if(nvram == NULL)
    {
        errno = EINVAL;
        return false;
    }

    /* no concurrent writes */
    if(pthread_mutex_lock(&nvram->lock) != 0)
    {
        /* errno set by calle */
        return false;
    }


    if(!nvram_table_init(nvram))
    {
        /* errno set by calle */
        pthread_mutex_unlock(&nvram->lock);
        return false;
    }

    /* now writing! */
    if(!nvram_table_remove(nvram, variable_name))
    {
        /* errno set by calle */
        pthread_mutex_unlock(&nvram->lock);
        return false;
    }

    pthread_mutex_unlock(&nvram->lock);

    return true;
}
