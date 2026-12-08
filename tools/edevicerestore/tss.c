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
#include <stdint.h>
#include <openssl/evp.h>
#include <curl/curl.h>
#include <sys/stat.h>
#include <inttypes.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>

#include "tss.h"
#include "img4.h"
#include "log.h"
#define EDR_TSS_URL_DEFAULT "https://gs.emexlabs.org/tss/controller?action=2"
#define EDR_TSS_MAX_RESPONSE (256 * 1024)

struct tss_response {
    uint8_t *data;
    size_t size;
};

static size_t edr_tss_receive(char *data,
                              size_t size,
                              size_t count,
                              void *opaque)
{
    struct tss_response *response = opaque;
    if(size && count > SIZE_MAX / size)
    {
        return 0;
    }

    size_t length = size * count;
    if(length > EDR_TSS_MAX_RESPONSE - response->size)
    {
        return 0;
    }

    uint8_t *buffer = realloc(response->data, response->size + length + 1);
    if(!buffer)
    {
        return 0;
    }

    response->data = buffer;

    memcpy(buffer + response->size, data, length);

    response->size += length;
    buffer[response->size] = 0;

    return length;
}

static int edr_tss_digest(const void *data,
                           size_t size,
                           uint8_t digest[64])
{
    EVP_MD_CTX *ctx = EVP_MD_CTX_new();
    if(!ctx)
    {
        return -1;
    }

    int ok = EVP_DigestInit_ex(ctx, EVP_shake256(), NULL) == 1 && EVP_DigestUpdate(ctx, data, size) == 1 && EVP_DigestFinalXOF(ctx, digest, 64) == 1;
    EVP_MD_CTX_free(ctx);

    return ok ? 0 : -1;
}

static int edr_tss_get_data(plist_t response,
                            const char *name,
                            uint8_t **out,
                            size_t *out_size)
{
    plist_t node = plist_dict_get_item(response, name);
    if(!node || plist_get_node_type(node) != PLIST_DATA)
    {
        return -1;
    }

    char *data = NULL;
    uint64_t size = 0;

    plist_get_data_val(node, &data, &size);
    if(!data || !size || size > 65536)
    {
        free(data);
        return -1;
    }

    *out = (uint8_t *)data;
    *out_size = (size_t)size;

    return 0;
}

void edr_tss_free(edr_tss_t *tss)
{
    free(tss->boot_ticket);
    free(tss->restore_ticket);
    free(tss->boot_manifest);

    memset(tss, 0, sizeof(*tss));
}

static int edr_tss_save_blob(plist_t request,
                             plist_t response,
                             uint64_t ecid,
                             const char *build,
                             const uint8_t nonce[32])
{
    char nonce_hex[65];
    char path[512];

    for(int i = 0; i < 32; i++)
    {
        snprintf(nonce_hex + i * 2, 3, "%02x", nonce[i]);
    }

    if(mkdir("shsh", 0700) != 0 && errno != EEXIST)
    {
        return -1;
    }

    int length = snprintf(path, sizeof(path), "shsh/%" PRIu64 "_EmexGeneric1,1_%s_%s.shsh2", ecid, build, nonce_hex);
    if(length < 0 || (size_t)length >= sizeof(path))
    {
        return -1;
    }

    plist_t blob = plist_copy(request);
    if(!blob)
    {
        return -1;
    }

    plist_dict_set_item(blob, "DeviceClass", plist_new_string("e642500ap"));
    plist_dict_set_item(blob, "ProductType", plist_new_string("EmexGeneric1,1"));
    plist_dict_set_item(blob, "BlobVersion", plist_new_uint(1));

    static const char *tickets[] = {
        "BootManifest",
        "ApImg4Ticket",
        "RestoreBootManifest"
    };

    for(int i = 0; i < 3; i++)
    {
        plist_t node = plist_dict_get_item(response, tickets[i]);
        if(!node || plist_get_node_type(node) != PLIST_DATA)
        {
            plist_free(blob);
            return -1;
        }
        plist_dict_set_item(blob, tickets[i], plist_copy(node));
    }

    char *xml = NULL;
    uint32_t size = 0;

    plist_to_xml(blob, &xml, &size);
    plist_free(blob);
    if(!xml || !size)
    {
        free(xml);
        return -1;
    }

    int fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0600);
    if(fd < 0)
    {
        free(xml);
        return -1;
    }

    FILE *file = fdopen(fd, "wb");
    if(!file)
    {
        close(fd);
        unlink(path);
        free(xml);
        return -1;
    }

    int ok = fwrite(xml, 1, size, file) == size;
    if(fclose(file) != 0)
    {
        ok = 0;
    }

    free(xml);
    if(!ok)
    {
        unlink(path);
        return -1;
    }

    edr_log(EDR_LOG_SUCCESS, "Saved SHSH2 blob: %s", path);

    return 0;
}

int edr_tss_request(edr_tss_t *tss,
                    zip_t *epsw,
                    plist_t manifest,
                    uint64_t ecid,
                    const uint8_t nonce[32],
                    bool save_shsh)
{
    static const char *components[] = {
        "LLB",
        "eBoot",
        "BootLogo",
        "KernelCache",
        "System",

        "eBSS",
        "eBEC",
        "RestoreLogo",
        "RestoreRamDisk",
        "RestoreKernelCache"
    };

    int result = -1;
    int curl_initialized = 0;

    char *build = NULL;
    char *xml = NULL;
    uint32_t xml_size = 0;

    plist_t request = NULL;
    plist_t response = NULL;

    CURL *curl = NULL;
    struct curl_slist *headers = NULL;
    struct tss_response received = {0};

    const char *url = getenv("EDR_TSS_URL");
    if(!url || !*url)
    {
        url = EDR_TSS_URL_DEFAULT;
    }

    plist_get_string_val(plist_dict_get_item(manifest, "ProductBuildVersion"), &build);
    if(!build || !ecid)
    {
        goto cleanup;
    }

    request = plist_new_dict();
    plist_dict_set_item(request, "ApECID", plist_new_uint(ecid));
    plist_dict_set_item(request, "ApNonce", plist_new_data((const char *)nonce, 32));
    plist_dict_set_item(request, "BuildVersion", plist_new_string(build));

    plist_t digests = plist_new_dict();

    plist_dict_set_item(request, "Manifest", digests);

    edr_log(EDR_LOG_INFO, "Measuring firmware components...");

    for(int i = 0; i < 10; i++)
    {
        size_t size = 0;

        uint8_t *payload = edr_epsw_extract_component( epsw, manifest, components[i], &size);
        if(!payload)
        {
            goto cleanup;
        }

        uint8_t digest[64];

        int rc = edr_tss_digest(payload, size, digest);
        free(payload);
        if(rc)
        {
            goto cleanup;
        }

        plist_dict_set_item(digests, components[i], plist_new_data((const char *)digest, sizeof(digest)));
    }

    plist_to_xml(request, &xml, &xml_size);
    if(!xml || !xml_size)
    {
        goto cleanup;
    }

    if(curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK)
    {
        goto cleanup;
    }

    curl_initialized = 1;
    curl = curl_easy_init();
    if(!curl)
    {
        goto cleanup;
    }

    headers = curl_slist_append(NULL, "Content-Type: application/xml");
    if(!headers)
    {
        goto cleanup;
    }

    curl_easy_setopt(curl, CURLOPT_URL, url);
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_POST, 1L);

    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, xml);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, (long)xml_size);

    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, edr_tss_receive);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &received);

    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 60L);

    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L);
    curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "http,https");

    edr_log(EDR_LOG_INFO, "Contacting TSS server %s...", url);

    CURLcode rc = curl_easy_perform(curl);
    if(rc != CURLE_OK)
    {
        edr_log(EDR_LOG_ERROR, "TSS connection failed: %s", curl_easy_strerror(rc));
        goto cleanup;
    }

    long http_status = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_status);
    if(!received.data || !received.size)
    {
        goto cleanup;
    }

    plist_from_xml((const char *)received.data, (uint32_t)received.size, &response);
    if(!response || plist_get_node_type(response) != PLIST_DICT)
    {
        goto cleanup;
    }

    plist_t status_node = plist_dict_get_item(response, "Status");
    uint64_t status = UINT64_MAX;
    if(status_node && plist_get_node_type(status_node) == PLIST_UINT)
    {
        plist_get_uint_val(status_node, &status);
    }

    if(http_status != 200 || status != 0)
    {
        char *message = NULL;
        plist_get_string_val(plist_dict_get_item(response, "Message"), &message);
        edr_log(EDR_LOG_ERROR, "TSS rejected firmware: %s", message ? message : "Authorization failed");
        free(message);
        goto cleanup;
    }

    if(edr_tss_get_data(response, "BootManifest", &tss->boot_ticket, &tss->boot_ticket_size) ||
       edr_tss_get_data(response, "ApImg4Ticket", &tss->restore_ticket, &tss->restore_ticket_size) ||
       edr_tss_get_data(response, "RestoreBootManifest", &tss->boot_manifest, &tss->boot_manifest_size))
    {
        goto cleanup;
    }
    edr_log(EDR_LOG_SUCCESS, "Received BootManifest");
    edr_log(EDR_LOG_SUCCESS, "Received ApImg4Ticket");
    edr_log(EDR_LOG_SUCCESS, "Received RestoreBootManifest");

    if(save_shsh && edr_tss_save_blob(request, response, ecid, build, nonce) != 0)
    {
        edr_log(EDR_LOG_WARNING, "Failed to save SHSH2 blob");
    }

    result = 0;

cleanup:
    if(curl)
    {
        curl_easy_cleanup(curl);
    }

    curl_slist_free_all(headers);

    if(curl_initialized)
    {
        curl_global_cleanup();
    }

    free(build);
    free(xml);
    free(received.data);

    plist_free(request);
    plist_free(response);

    if(result)
    {
        edr_tss_free(tss);
        edr_log(EDR_LOG_ERROR, "TSS request failed");
    }

    return result;
}

uint8_t *edr_tss_personalize(const edr_tss_t *tss,
                             zip_t *epsw,
                             plist_t manifest,
                             const char *component,
                             size_t *size)
{
    size_t im4p_size = 0;
    uint8_t *im4p = NULL;

    const uint8_t *ticket = NULL;
    size_t ticket_size = 0;
    if(strcmp(component, "RestoreBootManifest") == 0)
    {
        edr_log(EDR_LOG_INFO, "Personalizing %s...", component);
        return edr_img4_stitch(tss->boot_manifest, tss->boot_manifest_size, tss->restore_ticket, tss->restore_ticket_size, size);
    }

    plist_t entry = plist_dict_get_item(plist_dict_get_item(manifest, "Manifest"), component);
    if(!entry)
    {
        return NULL;
    }

    char *group = NULL;
    plist_get_string_val(plist_dict_get_item(entry, "ManifestGroup"), &group);
    if(!group)
    {
        return NULL;
    }

    if(strcmp(group, "Restore") == 0)
    {
        ticket = tss->restore_ticket;
        ticket_size = tss->restore_ticket_size;
    }
    else if(strcmp(group, "Boot") == 0)
    {
        ticket = tss->boot_ticket;
        ticket_size = tss->boot_ticket_size;
    }

    free(group);

    if(!ticket || !ticket_size)
    {
        return NULL;
    }

    im4p = edr_epsw_extract_component(epsw, manifest, component, &im4p_size);
    if(!im4p)
    {
        return NULL;
    }

    edr_log(EDR_LOG_INFO, "Personalizing %s...", component);

    uint8_t *img4 = edr_img4_stitch(im4p, im4p_size, ticket, ticket_size, size);

    free(im4p);
    return img4;
}
