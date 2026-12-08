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
#include <inttypes.h>
#include <unistd.h>
#include <errno.h>
#include <sys/wait.h>
#include <openssl/evp.h>
#include "tss.h"
#include "img4.h"
#include "log.h"

static int edr_tss_exec(const char *tool,
                        char *const args[])
{
    pid_t pid = fork();
    if(pid < 0)
    {
        return -1;
    }

    if(pid == 0)
    {
        execv(tool, args);
        _exit(127);
    }

    int status;
    pid_t result;

    do
    {
        result = waitpid(pid, &status, 0);
    }
    while(result < 0 && errno == EINTR);

    if(result < 0 || !WIFEXITED(status))
    {
        return -1;
    }

    return WEXITSTATUS(status) == 0 ? 0 : -1;
}

static int edr_tss_write(const char *path,
                         const void *data,
                         size_t size)
{
    FILE *f = fopen(path, "wb");
    if(!f)
    {
        return -1;
    }

    int result = fwrite(data, 1, size, f) == size ? 0 : -1;

    if(fclose(f) != 0)
    {
        result = -1;
    }

    return result;
}

static uint8_t *edr_tss_read(const char *path,
                             size_t *size)
{
    *size = 0;
    FILE *f = fopen(path, "rb");
    if(!f)
    {
        return NULL;
    }

    if(fseek(f, 0, SEEK_END) != 0)
    {
        fclose(f);
        return NULL;
    }

    long length = ftell(f);
    if(length <= 0 || length > 65536 ||
       fseek(f, 0, SEEK_SET) != 0)
    {
        fclose(f);
        return NULL;
    }

    uint8_t *data = malloc((size_t)length);
    if(!data)
    {
        fclose(f);
        return NULL;
    }

    if(fread(data, 1, (size_t)length, f) != (size_t)length)
    {
        fclose(f);
        free(data);
        return NULL;
    }

    fclose(f);
    *size = (size_t)length;
    return data;
}

void edr_tss_free(edr_tss_t *tss)
{
    free(tss->boot_ticket);
    free(tss->restore_ticket);
    free(tss->boot_manifest);
    memset(tss, 0, sizeof(*tss));
}

int edr_tss_request(edr_tss_t *tss,
                    zip_t *epsw,
                    plist_t manifest,
                    uint64_t ecid,
                    const uint8_t nonce[32],
                    const char *tool,
                    const char *keys)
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

    char directory[] = "/tmp/edr-tss-XXXXXX";

    if(!mkdtemp(directory))
    {
        return -1;
    }

    char paths[10][256];
    char boot_ticket[256];
    char restore_ticket[256];
    char boot_digest[256];
    char boot_manifest[256];

    int result = -1;

    for(int i = 0; i < 10; i++)
    {
        snprintf(paths[i], sizeof(paths[i]), "%s/%s.im4p", directory, components[i]);
    }

    snprintf(boot_ticket, sizeof(boot_ticket), "%s/boot.im4m", directory);
    snprintf(restore_ticket, sizeof(restore_ticket), "%s/restore.im4m", directory);
    snprintf(boot_digest, sizeof(boot_digest), "%s/boot.digest", directory);
    snprintf(boot_manifest, sizeof(boot_manifest), "%s/boot-manifest.im4p", directory);

    char ecid_string[19];
    char nonce_string[65];

    snprintf(ecid_string, sizeof(ecid_string), "0x%016" PRIx64, ecid);
    for(int i = 0; i < 32; i++)
    {
        snprintf(nonce_string + i * 2, 3, "%02x", (unsigned int)nonce[i]);
    }

    /* extract and validate all generic payloads */
    for(int i = 0; i < 10; i++)
    {
        size_t size = 0;

        uint8_t *payload = edr_epsw_extract_component(epsw, manifest, components[i], &size);
        if(!payload)
        {
            goto cleanup;
        }

        int err = edr_tss_write(paths[i], payload, size);
        free(payload);
        if(err != 0)
        {
            goto cleanup;
        }
    }

    /* persistent installation authorization */
    edr_log(EDR_LOG_INFO, "Requesting installed boot manifest...");

    char *boot_args[] = {
        (char *)tool,
        "--ecid", ecid_string,
        "--nonce", nonce_string,
        "manifest", (char *)keys,
        boot_ticket,
        paths[0], paths[1], paths[2],
        paths[3], paths[4],
        NULL
    };

    if(edr_tss_exec(tool, boot_args) != 0)
    {
        goto cleanup;
    }

    tss->boot_ticket = edr_tss_read(boot_ticket, &tss->boot_ticket_size);
    if(!tss->boot_ticket)
    {
        goto cleanup;
    }

    edr_log(EDR_LOG_SUCCESS, "Received %s", "BootManifest");

    /* bind the restore session to the installation IM4M */
    uint8_t digest[64];
    EVP_MD_CTX *ctx = EVP_MD_CTX_new();
    if(!ctx)
    {
        goto cleanup;
    }

    int hashed = EVP_DigestInit_ex(ctx, EVP_shake256(), NULL) == 1 && EVP_DigestUpdate(ctx, tss->boot_ticket, tss->boot_ticket_size) == 1 && EVP_DigestFinalXOF(ctx, digest, sizeof(digest)) == 1;
    EVP_MD_CTX_free(ctx);

    if(!hashed || edr_tss_write(boot_digest, digest, sizeof(digest)) != 0)
    {
        goto cleanup;
    }

    char *bman_args[] = { (char *)tool, "pack", "bman", "Authorized Installed Boot Manifest", boot_digest, boot_manifest, NULL };
    if(edr_tss_exec(tool, bman_args) != 0)
    {
        goto cleanup;
    }

    tss->boot_manifest = edr_tss_read(boot_manifest, &tss->boot_manifest_size);
    if(!tss->boot_manifest)
    {
        goto cleanup;
    }

    /* nonce restore authorization */
    edr_log(EDR_LOG_INFO, "Requesting personalized restore ticket...");

    char *restore_args[] = {
        (char *)tool,
        "--ecid", ecid_string,
        "--nonce", nonce_string,
        "manifest", (char *)keys,
        restore_ticket,
        paths[5], paths[6], paths[7],
        paths[8], paths[9],
        boot_manifest,
        NULL
    };

    if(edr_tss_exec(tool, restore_args) != 0)
    {
        goto cleanup;
    }

    tss->restore_ticket = edr_tss_read(
        restore_ticket, &tss->restore_ticket_size
    );

    if(!tss->restore_ticket)
    {
        goto cleanup;
    }

    edr_log(EDR_LOG_SUCCESS, "Received %s", "ApImg4Ticket");
    result = 0;

cleanup:
    for(int i = 0; i < 10; i++)
    {
        unlink(paths[i]);
    }

    unlink(boot_ticket);
    unlink(restore_ticket);
    unlink(boot_digest);
    unlink(boot_manifest);

    rmdir(directory);

    if(result != 0)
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
