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

#ifndef EDEVICRESTORE_RESTORE_H
#define EDEVICRESTORE_RESTORE_H

#include <stdint.h>
#include <stdbool.h>
#include <libusb.h>
#include "epsw.h"
#include "tss.h"

libusb_device_handle *edr_wait_on_restore(libusb_context *ctx);
int edr_restore_send(libusb_device_handle *client, const void *data, int size);

int edr_restore_send_command(libusb_device_handle *client, const char *command);

int edr_restore_receive(libusb_device_handle *client, void *buffer, int size, int *received);
int edr_restore_receive_response(libusb_device_handle *client, const char *expected);

int edr_restore_upload_epsw_component(libusb_device_handle *client, zip_t *epsw, plist_t manifest, const edr_tss_t *tss, const char *component);

/* bwahhh a tiny helper =3 */
static inline int edr_restore_command(libusb_device_handle *client,
                                      const char *command,
                                      const char *expected)
{
    int err = edr_restore_send_command(client, command);
    if(err != LIBUSB_SUCCESS)
    {
        return err;
    }

    return edr_restore_receive_response(client, expected);
}

int edr_restore_send_system(libusb_device_handle *client, const void *prefix, size_t prefix_size, const void *tail, size_t tail_size, const void *filesystem, size_t filesystem_size);
int edr_restore_send_payload_data(libusb_device_handle *client, const void *payload, size_t size, bool show_uploading);
int edr_restore_upload_system(libusb_device_handle *client, zip_t *epsw, plist_t manifest, const edr_tss_t *tss);

#endif /* EDEVICRESTORE_RESTORE_H */
