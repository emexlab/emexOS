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
#include <unistd.h>
#include "recovery.h"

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

const struct irecv_device_info *edr_wait_on_client(irecv_client_t *client,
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

irecv_error_t edr_upload_img4_payload(irecv_client_t client,
                                      const char *img4_path)
{
    return irecv_send_file(client, img4_path, IRECV_SEND_OPT_DFU_NOTIFY_FINISH);
}

irecv_error_t edr_upload_epsw_component(irecv_client_t client,
                                        zip_t *epsw,
                                        plist_t manifest,
                                        const char *component)
{
    size_t size = 0;
    unsigned char *payload = edr_epsw_extract_component(epsw, manifest, component, &size);
    if(payload == NULL)
    {
        return IRECV_E_UNKNOWN_ERROR;
    }

    printf("Sending %s (%zu bytes)...\n", component, size);

    irecv_error_t err = irecv_send_buffer(client, payload, size, IRECV_SEND_OPT_DFU_NOTIFY_FINISH);

    free(payload);
    return err;
}
