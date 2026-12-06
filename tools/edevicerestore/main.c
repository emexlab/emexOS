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
#include <stdint.h>
#include <unistd.h>
#include <string.h>
#include <inttypes.h>
#include <libirecovery.h>
#include <zip.h>
#include <plist/plist.h>
#include <openssl/sha.h>

typedef uint64_t edevice_ecid_t;

static int edr_progress_callback(irecv_client_t client,
                                 const irecv_event_t *event)
{
    double progress = event->progress;

    if(progress < 0.0)
    {
        return 0;
    }

    if(progress > 100.0)
    {
        progress = 100.0;
    }

    /*
     * variables almost on GNU sexual commentary level
     * and luckily iot is not a boolean.
     */
    int filled = (int)(progress / 2.0);
    printf("\rUploading [");
    for(int i = 0; i < 50; i++)
    {
        putchar(i < filled ? '=' : ' ');
    }
    printf("] %5.1f%% ", progress);

    if(progress >= 100.0)
    {
        putchar('\n');
    }

    fflush(stdout);
    return 0;
}

static const struct irecv_device_info *edr_wait_on_client(irecv_client_t *client,
                                                          edevice_ecid_t ecid)
{
    irecv_error_t err;

    /*
     * we're so fucking needy >~<
     *
     * I love to keep asking him to give
     * me attention.
     */
    err = irecv_open_with_ecid(client, ecid);
    if(err == IRECV_E_SUCCESS)
    {
        goto success;
    }

    /*
     * the amount of times he came close to me
     * (friends told me that I shall do more comments
     * again, because I cried that my habbit of writing
     * comments may look like AI, but they disagreed and
     * I have now the joy of my life)
     */
    for(int count = 0; count < 10; count++)
    {
        sleep(1);
        err = irecv_open_with_ecid(client, ecid);
        if(err == IRECV_E_SUCCESS)
        {
            goto success;
        }
    }

success:
    /* we need the progress */
    irecv_event_subscribe(*client, IRECV_PROGRESS, edr_progress_callback, NULL);
    return irecv_get_device_info(*client);
}

static irecv_error_t edr_upload_img4_payload(irecv_client_t client,
                                             const char *img4_path)
{
    return irecv_send_file(client, img4_path, IRECV_SEND_OPT_DFU_NOTIFY_FINISH);
}

static unsigned char *edr_epsw_extract_file(zip_t *epsw,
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
        zip_int64_t count = zip_fread(
            file,
            buffer + offset,
            stat.size - offset
        );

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

int main(int argc, char *argv[])
{
    const char *epsw_path = NULL;

    if(argc < 2)
    {
        fprintf(stderr, "Usage: %s <epsw archive path>\n", argv[0]);
        return 1;
    }

    /**
     * Looking for device
     **/
    irecv_client_t client = NULL;
    const struct irecv_device_info *info = edr_wait_on_client(&client, 0);
    if(info == NULL)
    {
        fprintf(stderr, "ERROR: couldn't connect to the device\n");
        return 1;
    }

    /* checking mode */
    int mode = 0;
    if(irecv_get_mode(client, &mode) != IRECV_E_SUCCESS)
    {
        fprintf(stderr, "ERROR: couldn't get the mode the device is in\n");
        return 1;
    }

    if(mode != IRECV_K_DFU_MODE)
    {
        fprintf(stderr, "ERROR: your device is not in DFU mode, please reboot it into DFU mode\n");
        return 1;
    }

    /* okay guys here it is */
    printf("Found device in DFU mode\n");
    printf("ECID: %llu\n", info->ecid);

    /* there is only one anyways ;-; */
    printf("Identified device as e642500ap, EmexGeneric1,1\n");

    /**
     * SecureROM -> Recovery Mode
     **/
    printf("Sending eBSS...\n");
    irecv_error_t err = edr_upload_img4_payload(client, "eBoot/Build/img4/ebss.img4");
    if(err != IRECV_E_SUCCESS)
    {
        fprintf(stderr, "ERROR: failed sending eBSS to device: %s\n", irecv_strerror(err));
        return 1;
    }

    irecv_close(client);
    info = edr_wait_on_client(&client, info->ecid);
    if(info == NULL)
    {
        fprintf(stderr, "ERROR: couldn't connect to the device\n");
        return 1;
    }

    printf("Sending eBEC...\n");
    err = edr_upload_img4_payload(client, "eBoot/Build/img4/ebec.img4");
    if(err != IRECV_E_SUCCESS)
    {
        fprintf(stderr, "ERROR: failed sending eBEC to device: %s\n", irecv_strerror(err));
        return 1;
    }

    /* checking if device sits in Recovery Mode */
    if(irecv_get_mode(client, &mode) != IRECV_E_SUCCESS)
    {
        fprintf(stderr, "ERROR: couldn't get the mode the device is in\n");
        return 1;
    }

    if(mode >= IRECV_K_RECOVERY_MODE_1 &&
       mode <= IRECV_K_RECOVERY_MODE_4)
    {
        fprintf(stderr, "ERROR: your device is not in Recovery mode, please reboot it into DFU mode and try again\n");
        return 1;
    }

    printf("Recovery Mode Environment:\n");

    irecv_close(client);
    return 0;
}
