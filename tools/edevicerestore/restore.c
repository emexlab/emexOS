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
#include <unistd.h>
#include "restore.h"

#define EDR_RESTORE_VID 0xe640
#define EDR_RESTORE_PID 0x0004
#define EDR_RESTORE_OUT 0x01
#define EDR_RESTORE_IN  0x82

#define EDR_USB_TIMEOUT 5000

/* USB is horrible~ */
libusb_device_handle *edr_wait_on_restore(libusb_context *ctx)
{
    printf("Waiting for device to enter Restore mode...\n");

    for(int count = 0; count < 120; count++)
    {
        libusb_device **devices = NULL;
        ssize_t num = libusb_get_device_list(ctx, &devices);
        if(num < 0)
        {
            sleep(1);
            continue;
        }

        for(ssize_t i = 0; i < num; i++)
        {
            struct libusb_device_descriptor desc;
            if(libusb_get_device_descriptor(devices[i], &desc) != 0)
            {
                continue;
            }

            if(desc.idVendor != 0xe640 || desc.idProduct != 0x0004)
            {
                continue;
            }

            libusb_device_handle *device = NULL;
            if(libusb_open(devices[i], &device) != 0)
            {
                continue;
            }

            int err = libusb_set_configuration(device, 1);
            if(err == 0)
            {
                err = libusb_claim_interface(device, 0);
            }

            if(err == 0)
            {
                libusb_free_device_list(devices, 1);
                printf("Found device in Restore mode\n");
                return device;
            }

            fprintf(stderr, "USB error: %s\n", libusb_error_name(err));
            libusb_close(device);
        }

        libusb_free_device_list(devices, 1);
        sleep(1);
    }

    return NULL;
}

int edr_restore_send(libusb_device_handle *client,
                     const void *data,
                     int size)
{
    int transferred = 0;

    int err = libusb_bulk_transfer(client, EDR_RESTORE_OUT, (unsigned char *)data, size, &transferred, EDR_USB_TIMEOUT);
    if(err != LIBUSB_SUCCESS)
    {
        return err;
    }

    if(transferred != size)
    {
        return LIBUSB_ERROR_IO;
    }

    return LIBUSB_SUCCESS;
}

int edr_restore_send_command(libusb_device_handle *client,
                             const char *command)
{
    /* hewwo restored~~ >W< */
    char buffer[1024];
    int size = snprintf(buffer, sizeof(buffer), "%s\n", command);
    if(size < 0 || (size_t)size >= sizeof(buffer))
    {
        return LIBUSB_ERROR_INVALID_PARAM;
    }
    return edr_restore_send(client, buffer, size);
}


