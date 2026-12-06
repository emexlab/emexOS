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
#include <stdint.h>
#include <unistd.h>
#include <inttypes.h>
#include <libirecovery.h>

typedef uint64_t edevice_ecid_t;

const struct irecv_device_info *wait_on_client(irecv_client_t *client,
                                               edevice_ecid_t ecid)
{
    irecv_error_t err;

    /*
     * we're so fucking needy >~<
     *
     * I love to keep asking him to open
     * me up.
     */
    err = irecv_open_with_ecid(client, ecid);
    if(err == IRECV_E_SUCCESS)
    {
        goto success;
    }

    /*
     * the amount of times he came inside (friends
     * told me that I shall do more comments again,
     * because I cried that my habbit of writing comments
     * may look like AI, but they disagreed and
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
    return irecv_get_device_info(*client);
}

int main(void)
{
    irecv_client_t client = NULL;

    const struct irecv_device_info *info = wait_on_client(&client, 0);
    if(info == NULL)
    {
        fprintf(stderr, "ERROR: couldn't connect to the device\n");
        return -1;
    }

    /* checking mode */
    int mode = 0;
    if(irecv_get_mode(client, &mode) != IRECV_E_SUCCESS)
    {
        fprintf(stderr, "ERROR: couldn't get the mode the device is in\n");
        return -1;
    }

    if(mode != IRECV_K_DFU_MODE)
    {
        fprintf(stderr, "ERROR: your device is not in DFU mode, please reboot it into DFU mode\n");
        return -1;
    }

    printf("Found device in DFU mode\n");
    printf("ECID: %llu\n", info->ecid);

    irecv_close(client);
    return 0;
}
