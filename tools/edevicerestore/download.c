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

#include "download.h"

#include <curl/curl.h>
#include <json-c/json.h>
#include <openssl/evp.h>
#include <ctype.h>
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>

#define GS_URL          "https://gs.emexlabs.org"
#define FIRMWARE_API    GS_URL "/api/v1/firmware"
#define PRODUCT_TYPE    "EmexGeneric1,1"
#define METADATA_LIMIT  (1024 * 1024)
#define ARCHIVE_LIMIT   (8ULL * 1024 * 1024 * 1024)
#define BUILD_CHARS     "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789._-"

struct metadata {
    char data[METADATA_LIMIT + 1];
    size_t size;
};

struct firmware {
    const char *build;
    const char *version;
    const char *sha256;
    const char *filename;
    const char *url;
    uint64_t size;
};

struct transfer {
    FILE *file;
    EVP_MD_CTX *hash;
    uint64_t received;
    uint64_t expected;
};

static CURL *connection(const char *url)
{
    CURL *curl = curl_easy_init();
    if(!curl)
    {
        return NULL;
    }

    curl_easy_setopt(curl, CURLOPT_URL, url);
    curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "https");
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 15L);
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 1024L);
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 60L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_FAILONERROR, 1L);
    return curl;
}

static int perform(CURL *curl)
{
    CURLcode result = curl_easy_perform(curl);
    long status = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);

    if(result != CURLE_OK || status != 200)
    {
        fprintf(stderr, "Firmware request failed: HTTP %ld (%s)\n",
                status, curl_easy_strerror(result));
        return -1;
    }
    return 0;
}

static size_t receive_metadata(char *data, size_t size, size_t count, void *arg)
{
    struct metadata *metadata = arg;
    if(size && count > SIZE_MAX / size)
    {
        return 0;
    }

    size_t bytes = size * count;
    if(bytes > METADATA_LIMIT - metadata->size)
    {
        return 0;
    }

    memcpy(metadata->data + metadata->size, data, bytes);
    metadata->size += bytes;
    metadata->data[metadata->size] = '\0';
    return bytes;
}

static json_object *fetch_catalog(void)
{
    struct metadata *metadata = calloc(1, sizeof(*metadata));
    CURL *curl = connection(FIRMWARE_API);
    json_object *catalog = NULL;
    if(!metadata || !curl)
    {
        goto done;
    }

    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 120L);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, receive_metadata);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, metadata);
    if(perform(curl))
    {
        goto done;
    }

    struct json_tokener *parser = json_tokener_new();
    if(!parser)
    {
        goto done;
    }

    json_tokener_set_flags(parser, JSON_TOKENER_STRICT);
    catalog = json_tokener_parse_ex(parser, metadata->data, (int)metadata->size);
    if(json_tokener_get_error(parser) != json_tokener_success)
    {
        json_object_put(catalog);
        catalog = NULL;
    }
    json_tokener_free(parser);

done:
    if(curl)
    {
        curl_easy_cleanup(curl);
    }
    free(metadata);
    return catalog;
}

static json_object *field(json_object *object, const char *name, enum json_type type)
{
    json_object *value = NULL;
    if(!object || !json_object_object_get_ex(object, name, &value) ||
       !json_object_is_type(value, type))
    {
        return NULL;
    }
    return value;
}

static const char *string_field(json_object *object, const char *name)
{
    json_object *value = field(object, name, json_type_string);
    if(!value)
    {
        return NULL;
    }

    const char *string = json_object_get_string(value);
    if(strlen(string) != (size_t)json_object_get_string_len(value))
    {
        return NULL;
    }
    return string;
}

static bool valid_build(const char *build)
{
    return build && *build && *build != '.' && strlen(build) <= 64 &&
           strspn(build, BUILD_CHARS) == strlen(build);
}

static bool signing_enabled(json_object *row)
{
    return json_object_get_boolean(field(row, "signed", json_type_boolean));
}

static bool compatible_product(json_object *row,
                               const char *product_type)
{
    if(!product_type)
    {
        return false;
    }

    size_t expected_len = strlen(product_type);
    const char *product = string_field(row, "product");
    if(product && !strcmp(product, product_type))
    {
        return true;
    }

    json_object *products = field(row, "products", json_type_array);
    if(!products)
    {
        return false;
    }

    for(size_t i = 0; i < json_object_array_length(products); i++)
    {
        json_object *item = json_object_array_get_idx(products, i);
        if(json_object_is_type(item, json_type_string) && (size_t)json_object_get_string_len(item) == expected_len && !strcmp(json_object_get_string(item), product_type))
        {
            return true;
        }
    }
    return false;
}

static bool valid_filename(const char *filename)
{
    if(!filename || !*filename || *filename == '.')
    {
        return false;
    }

    size_t length = strlen(filename);
    if(length <= 5 || length > 255)
    {
        return false;
    }

    if(strspn(filename, BUILD_CHARS) != length)
    {
        return false;
    }

    return strcmp(filename + length - 5, ".epsw") == 0;
}

static bool read_firmware(json_object *row, struct firmware *firmware)
{
    const char *build = string_field(row, "build");
    const char *version = string_field(row, "version");
    const char *sha256 = string_field(row, "sha256");
    const char *filename = string_field(row, "filename");
    const char *url = string_field(row, "url");

    json_object *size = field(row, "size", json_type_int);
    int64_t bytes = size ? json_object_get_int64(size) : 0;

    if(!valid_build(build) ||
       !version || !*version ||
       strspn(version, BUILD_CHARS) != strlen(version) ||
       !sha256 || strlen(sha256) != 64 ||
       strspn(sha256, "0123456789abcdef") != 64 ||
       bytes <= 0 || (uint64_t)bytes > ARCHIVE_LIMIT ||
       !valid_filename(filename) || !url)
    {
        return false;
    }

    char expected_url[512];
    int length = snprintf(expected_url, sizeof(expected_url), "/firmware/%s", filename);
    if(length < 0 || (size_t)length >= sizeof(expected_url) || strcmp(url, expected_url) != 0)
    {
        return false;
    }

    *firmware = (struct firmware){
        .build = build,
        .version = version,
        .sha256 = sha256,
        .filename = filename,
        .url = url,
        .size = (uint64_t)bytes
    };

    return true;
}

static int choose_firmware(const char *product_type,
                           const struct firmware *choices,
                           size_t count)
{
    printf("The following firmwares are currently being signed for %s:\n", product_type);
    for(size_t i = 0; i < count; i++)
    {
        printf(" [%zu] %s (build %s)\n", i + 1, choices[i].version, choices[i].build);
    }

    for(;;)
    {
        char input[64];
        char *end;
        printf("Select the firmware you want to restore: ");
        fflush(stdout);

        if(!fgets(input, sizeof(input), stdin) || input[0] == '\n')
        {
            return -1;
        }
        if(!strchr(input, '\n') && !feof(stdin))
        {
            int ch;
            while((ch = getchar()) != '\n' && ch != EOF)
            {
            }
            continue;
        }

        errno = 0;
        unsigned long selection = strtoul(input, &end, 10);
        while(isspace((unsigned char)*end))
        {
            end++;
        }
        if(!errno && !*end && selection > 0 && selection <= count)
        {
            return (int)(selection - 1);
        }
        printf("Invalid input value. Must be in range: 1..%zu\n", count);
    }
}

static int select_firmware(json_object *catalog,
                           const char *product_type,
                           const char *requested,
                           bool automatic,
                           struct firmware *selected)
{
    json_object *rows = field(catalog, "builds", json_type_array);
    if(!rows)
    {
        fprintf(stderr, "Invalid firmware catalog\n");
        return -1;
    }

    size_t length = json_object_array_length(rows);
    struct firmware *choices = calloc(length ? length : 1, sizeof(*choices));
    if(!choices)
    {
        return -1;
    }

    size_t count = 0;
    for(size_t i = 0; i < length; i++)
    {
        json_object *row = json_object_array_get_idx(rows, i);
        struct firmware firmware;
        if(!signing_enabled(row) || !compatible_product(row, product_type) ||
           !read_firmware(row, &firmware))
        {
            continue;
        }
        if(requested && strcmp(requested, firmware.build))
        {
            continue;
        }
        choices[count++] = firmware;
    }

    int index = -1;
    if(!count)
    {
        fprintf(stderr, "No compatible signed firmware found for %s\n", PRODUCT_TYPE);
    }
    else if(automatic || requested)
    {
        index = 0;
    }
    else
    {
        index = choose_firmware(product_type, choices, count);
    }

    if(index >= 0)
    {
        *selected = choices[index];
    }
    free(choices);
    return index >= 0 ? 0 : -1;
}

static bool hash_matches(EVP_MD_CTX *hash, const char *expected)
{
    unsigned char digest[32];
    unsigned int length = 0;
    char hex[65];

    if(EVP_DigestFinal_ex(hash, digest, &length) != 1 || length != sizeof(digest))
    {
        return false;
    }
    for(size_t i = 0; i < sizeof(digest); i++)
    {
        snprintf(hex + i * 2, 3, "%02x", digest[i]);
    }
    return !strcmp(hex, expected);
}

static bool verify_file(const char *path, const struct firmware *firmware)
{
    FILE *file = fopen(path, "rb");
    if(!file)
    {
        return false;
    }

    EVP_MD_CTX *hash = EVP_MD_CTX_new();
    bool valid = hash && EVP_DigestInit_ex(hash, EVP_sha256(), NULL) == 1;
    unsigned char buffer[65536];
    uint64_t received = 0;
    size_t bytes;

    while(valid && (bytes = fread(buffer, 1, sizeof(buffer), file)) != 0)
    {
        if(bytes > firmware->size - received || EVP_DigestUpdate(hash, buffer, bytes) != 1)
        {
            valid = false;
            break;
        }
        received += bytes;
    }

    valid = valid && !ferror(file) && received == firmware->size &&
            hash_matches(hash, firmware->sha256);
    EVP_MD_CTX_free(hash);
    fclose(file);
    return valid;
}

static size_t receive_archive(char *data, size_t size, size_t count, void *arg)
{
    struct transfer *transfer = arg;
    if(size && count > SIZE_MAX / size)
    {
        return 0;
    }

    size_t bytes = size * count;
    if(bytes > transfer->expected - transfer->received ||
       fwrite(data, 1, bytes, transfer->file) != bytes ||
       EVP_DigestUpdate(transfer->hash, data, bytes) != 1)
    {
        return 0;
    }
    transfer->received += bytes;
    return bytes;
}

static int progress(void *arg, curl_off_t total, curl_off_t now,
                    curl_off_t upload_total, curl_off_t uploaded)
{
    (void)total;
    (void)upload_total;
    (void)uploaded;

    struct transfer *transfer = arg;
    double fraction = (double)now / (double)transfer->expected;
    if(fraction > 1.0)
    {
        fraction = 1.0;
    }
    if(fraction < 0.0)
    {
        fraction = 0.0;
    }

    char bar[51];
    size_t filled = (size_t)(fraction * 50);
    memset(bar, '=', filled);
    memset(bar + filled, ' ', 50 - filled);
    bar[50] = '\0';
    fprintf(stderr, "\rDownloading [%s] %5.1f%%", bar, fraction * 100);
    fflush(stderr);
    return 0;
}

static int download_archive(const struct firmware *firmware, const char *path)
{
    char url[512];
    int urlLength = snprintf(url, sizeof(url), GS_URL "%s", firmware->url);
    if(urlLength < 0 || (size_t)urlLength >= sizeof(url))
    {
        return -1;
    }

    /* Keep the temporary file beside the final archive for atomic publication. */
    char temporary[4096];
    int length = snprintf(temporary, sizeof(temporary), "%s.part.XXXXXX", path);
    if(length < 0 || (size_t)length >= sizeof(temporary))
    {
        return -1;
    }

    int fd = mkstemp(temporary);
    if(fd < 0)
    {
        perror("mkstemp");
        return -1;
    }

    struct transfer transfer = { .expected = firmware->size };
    transfer.file = fdopen(fd, "wb");
    if(!transfer.file)
    {
        close(fd);
        unlink(temporary);
        return -1;
    }

    int result = -1;
    CURL *curl = NULL;
    transfer.hash = EVP_MD_CTX_new();
    if(!transfer.hash || EVP_DigestInit_ex(transfer.hash, EVP_sha256(), NULL) != 1)
    {
        goto done;
    }

    curl = connection(url);
    if(!curl)
    {
        goto done;
    }

    printf("Downloading firmware (%s)\n", url);
    fflush(stdout);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, receive_archive);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &transfer);
    curl_easy_setopt(curl, CURLOPT_MAXFILESIZE_LARGE, (curl_off_t)transfer.expected);
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, progress);
    curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &transfer);

    int status = perform(curl);
    fputc('\n', stderr);
    if(status || transfer.received != firmware->size ||
       !hash_matches(transfer.hash, firmware->sha256))
    {
        fprintf(stderr, "EPSW download or integrity check failed\n");
        goto done;
    }

    int io_error = fflush(transfer.file);
    if(!io_error)
    {
        io_error = fsync(fileno(transfer.file));
    }
    if(fclose(transfer.file))
    {
        io_error = -1;
    }
    transfer.file = NULL;
    if(io_error)
    {
        perror("EPSW write");
        goto done;
    }

    /* Never overwrite an existing archive. */
    if(link(temporary, path))
    {
        perror("publish EPSW");
        goto done;
    }

    printf("Verified SHA-256. Saved %s\n", path);
    result = 0;

done:
    if(transfer.file)
    {
        fclose(transfer.file);
    }
    EVP_MD_CTX_free(transfer.hash);
    if(curl)
    {
        curl_easy_cleanup(curl);
    }
    unlink(temporary);
    return result;
}

int edr_firmware_list(const char *product_type)
{
    if(curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK)
    {
        return -1;
    }

    json_object *catalog = fetch_catalog();
    json_object *rows = field(catalog, "builds", json_type_array);
    int result = -1;

    if(rows)
    {
        printf("%-16s %-16s %s\n", "Build", "Version", "Signing");
        for(size_t i = 0; i < json_object_array_length(rows); i++)
        {
            json_object *row = json_object_array_get_idx(rows, i);
            if(!compatible_product(row, product_type))
            {
                continue;
            }
            const char *build = string_field(row, "build");
            const char *version = string_field(row, "version");
            if(valid_build(build))
            {
                printf("%-16s %-16s %s\n", build, version ? version : "?", signing_enabled(row) ? "YES" : "NO");
            }
        }
        result = 0;
    }
    else
    {
        fprintf(stderr, "Invalid firmware catalog\n");
    }

    json_object_put(catalog);
    curl_global_cleanup();
    return result;
}

int edr_firmware_download(const char *product_type,
                          const char *requested,
                          int automatic,
                          char *path,
                          size_t capacity)
{
    if(requested && !valid_build(requested))
    {
        fprintf(stderr, "Invalid build\n");
        return -1;
    }
    if(curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK)
    {
        return -1;
    }

    int result = -1;
    json_object *catalog = fetch_catalog();
    struct firmware firmware;
    if(select_firmware(catalog, product_type, requested, automatic, &firmware))
    {
        goto done;
    }

    printf("Selected firmware %s (build %s)\n", firmware.version, firmware.build);
    int length = snprintf(path, capacity, "%s", firmware.filename);
    if(length < 0 || (size_t)length >= capacity)
    {
        goto done;
    }

    struct stat existing;
    if(lstat(path, &existing) == 0)
    {
        if(S_ISREG(existing.st_mode) && verify_file(path, &firmware))
        {
            printf("Using verified EPSW: %s\n", path);
            result = 0;
        }
        else
        {
            fprintf(stderr, "Existing file %s does not match server metadata; move it aside first\n", path);
        }
        goto done;
    }
    if(errno != ENOENT)
    {
        perror(path);
        goto done;
    }

    result = download_archive(&firmware, path);

done:
    json_object_put(catalog);
    curl_global_cleanup();
    return result;
}
