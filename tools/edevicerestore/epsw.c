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
#include <string.h>
#include <openssl/sha.h>
#include "epsw.h"
#include "log.h"

unsigned char *edr_epsw_extract_file(zip_t *epsw,
                                     const char *path,
                                     size_t *size,
                                     size_t limit)
{
    struct zip_stat stat;
    zip_stat_init(&stat);

    *size = 0;

    if(zip_stat(epsw, path, 0, &stat) != 0)
    {
        fprintf(stderr, "ERROR: couldn't find %s in EPSW\n", path);
        return NULL;
    }

    if(!(stat.valid & ZIP_STAT_SIZE) || stat.size == 0 || stat.size > limit)
    {
        return NULL;
    }

    zip_file_t *file = zip_fopen(epsw, path, 0);
    if(file == NULL)
    {
        return NULL;
    }

    unsigned char *buffer = malloc((size_t)stat.size);
    if(buffer == NULL)
    {
        zip_fclose(file);
        return NULL;
    }

    size_t offset = 0;
    while(offset < stat.size)
    {
        zip_int64_t count = zip_fread(file, buffer + offset, stat.size - offset);
        if(count <= 0)
        {
            free(buffer);
            zip_fclose(file);
            return NULL;
        }

        offset += (size_t)count;
    }

    if(zip_fclose(file) != 0)
    {
        free(buffer);
        return NULL;
    }

    *size = offset;
    return buffer;
}

plist_t edr_epsw_read_manifest(zip_t *epsw)
{
    size_t size = 0;

    unsigned char *buffer = edr_epsw_extract_file(epsw, "BuildManifest.plist", &size, 1024 * 1024);
    if(buffer == NULL)
    {
        return NULL;
    }

    plist_t manifest = NULL;
    plist_from_memory((const char *)buffer, (uint32_t)size, &manifest, NULL);

    free(buffer);
    return manifest;
}

unsigned char *edr_epsw_extract_component(zip_t *epsw,
                                          plist_t manifest,
                                          const char *component,
                                          size_t *size)
{
    plist_t entries = plist_dict_get_item(manifest, "Manifest");
    plist_t entry = plist_dict_get_item(entries, component);

    if(entry == NULL)
    {
        fprintf(stderr, "ERROR: missing component %s\n", component);
        return NULL;
    }

    char *path = NULL;
    plist_get_string_val(plist_dict_get_item(entry, "Path"), &path);
    if(path == NULL)
    {
        return NULL;
    }

    uint64_t expected_size = 0;
    plist_get_uint_val(plist_dict_get_item(entry, "Size"), &expected_size);
    edr_log(EDR_LOG_INFO, "Extracting %s (%s)...", component, path);

    unsigned char *buffer = edr_epsw_extract_file(epsw, path, size, 512UL * 1024 * 1024);

    free(path);
    if(buffer == NULL)
    {
        return NULL;
    }

    if(*size != expected_size)
    {
        free(buffer);
        return NULL;
    }

    unsigned char digest[SHA256_DIGEST_LENGTH];
    SHA256(buffer, *size, digest);
    char *expected_digest = NULL;
    uint64_t digest_size = 0;

    plist_get_data_val(plist_dict_get_item(entry, "SHA256"), &expected_digest, &digest_size);

    if(expected_digest == NULL || digest_size != SHA256_DIGEST_LENGTH || memcmp(digest, expected_digest, SHA256_DIGEST_LENGTH) != 0)
    {
        fprintf(stderr, "ERROR: checksum mismatch for %s\n", component);
        free(expected_digest);
        free(buffer);
        return NULL;
    }

    free(expected_digest);
    return buffer;
}
