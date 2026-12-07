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
#include "log.h"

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
     * and luckily it is not a boolean.
     *
     * sadddd the filled variable is gone =<
     */
    edr_log_progress("Uploading", progress);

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
    for(int count = 0; count < 80; count++)
    {
        usleep(125000);
        err = irecv_open_with_ecid(client, ecid);
        if(err == IRECV_E_SUCCESS)
        {
            goto success;
        }
    }

    return NULL;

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
                                        const edr_tss_t *tss,
                                        const char *component)
{
    size_t size = 0;
    unsigned char *payload = edr_tss_personalize(tss, epsw, manifest, component, &size);
    if(payload == NULL)
    {
        return IRECV_E_UNKNOWN_ERROR;
    }

    edr_log(EDR_LOG_INFO, "Sending %s (%zu bytes)...", component, size);

    irecv_error_t err = irecv_send_buffer(client, payload, size, IRECV_SEND_OPT_DFU_NOTIFY_FINISH);

    free(payload);
    return err;
}
