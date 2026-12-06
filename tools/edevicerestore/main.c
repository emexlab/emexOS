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
#include <libusb.h>
#include "epsw.h"
#include "recovery.h"
#include "restore.h"

int main(int argc, char *argv[])
{
    if(argc < 2)
    {
        fprintf(stderr, "Usage: %s <epsw archive path>\n", argv[0]);
        return 1;
    }

    int zip_error = 0;
    zip_t *epsw = zip_open(argv[1], ZIP_RDONLY, &zip_error);
    if(epsw == NULL)
    {
        fprintf(stderr, "ERROR: couldn't open EPSW\n");
        return 1;
    }

    plist_t manifest = edr_epsw_read_manifest(epsw);
    if(manifest == NULL)
    {
        fprintf(stderr, "ERROR: couldn't read BuildManifest\n");
        zip_close(epsw);
        goto fail;
    }

    /**
     * Looking for device
     **/
    irecv_client_t client = NULL;
    const struct irecv_device_info *info = edr_wait_on_client(&client, 0);
    if(info == NULL)
    {
        fprintf(stderr, "ERROR: couldn't connect to the device\n");
        goto fail;
    }

    /* checking mode */
    int mode = 0;
    if(irecv_get_mode(client, &mode) != IRECV_E_SUCCESS)
    {
        fprintf(stderr, "ERROR: couldn't get the mode the device is in\n");
        goto fail_close_device;
    }

    if(mode != IRECV_K_DFU_MODE)
    {
        fprintf(stderr, "ERROR: your device is not in DFU mode, please reboot it into DFU mode\n");
        goto fail_close_device;
    }

    /* okay guys here it is */
    printf("Found device in DFU mode\n");
    printf("ECID: %llu\n", info->ecid);

    /* there is only one anyways ;-; */
    printf("Identified device as e642500ap, EmexGeneric1,1\n");

    /**
     * SecureROM -> Recovery Mode
     **/
    irecv_error_t err = edr_upload_epsw_component(client, epsw, manifest, "eBSS");
    if(err != IRECV_E_SUCCESS)
    {
        fprintf(stderr, "ERROR: failed sending eBSS to device: %s\n", irecv_strerror(err));
        goto fail_close_device;
    }

    irecv_close(client);
    info = edr_wait_on_client(&client, info->ecid);
    if(info == NULL)
    {
        fprintf(stderr, "ERROR: couldn't connect to the device\n");
        goto fail;
    }

    err = edr_upload_epsw_component(client, epsw, manifest, "eBEC");
    if(err != IRECV_E_SUCCESS)
    {
        fprintf(stderr, "ERROR: failed sending eBEC to device: %s\n", irecv_strerror(err));
        goto fail_close_device;
    }

    irecv_close(client);
    info = edr_wait_on_client(&client, info->ecid);
    if(info == NULL)
    {
        fprintf(stderr, "ERROR: couldn't connect to the device\n");
        goto fail;
    }

    /* checking if device sits in Recovery Mode */
    if(irecv_get_mode(client, &mode) != IRECV_E_SUCCESS)
    {
        fprintf(stderr, "ERROR: couldn't get the mode the device is in\n");
        goto fail_close_device;
    }

    if(mode < IRECV_K_RECOVERY_MODE_1 ||
       mode > IRECV_K_RECOVERY_MODE_4)
    {
        fprintf(stderr, "ERROR: your device is not in Recovery mode, please reboot it into DFU mode and try again\n");
        goto fail_close_device;
    }

    /* now we gotta need this */
    printf("Recovery Mode Environment:\n");
    char *value = NULL;

    /* reporting to use in what environment we are in */
    err = irecv_getenv(client, "build-version", &value);
    if(err == IRECV_E_SUCCESS)
    {
        printf("eBoot build-version=%s\n", value);
        free(value);
    }
    else
    {
        fprintf(stderr, "ERROR: couldn't get build-version env: %s\n", irecv_strerror(err));
        goto fail_close_device;
    }

    value = NULL;
    err = irecv_getenv(client, "build-style", &value);
    if(err == IRECV_E_SUCCESS)
    {
        printf("eBoot build-style=%s\n", value);
        free(value);
    }
    else
    {
        fprintf(stderr, "ERROR: couldn't get build-style env: %s\n", irecv_strerror(err));
        goto fail_close_device;
    }

    /**
     * Recovery Mode -> Restore Mode
     **/
    err = edr_upload_epsw_component(client, epsw, manifest, "RestoreBootManifest");
    if(err != IRECV_E_SUCCESS)
    {
        fprintf(stderr, "ERROR: failed sending RestoreBootManifest to device: %s\n", irecv_strerror(err));
        goto fail_close_device;
    }

    err = irecv_send_command(client, "boot-manifest");
    if(err != IRECV_E_SUCCESS)
    {
        fprintf(stderr, "ERROR: couldn't send command: %s\n", irecv_strerror(err));
        goto fail_close_device;
    }
    
    err = edr_upload_epsw_component(client, epsw, manifest, "RestoreLogo");
    if(err != IRECV_E_SUCCESS)
    {
        fprintf(stderr, "ERROR: failed sending RestoreLogo to device: %s\n", irecv_strerror(err));
        goto fail_close_device;
    }

    /* "'Let there be light.' That's, uh... God. I was quoting God." - Wheatley */
    err = irecv_send_command(client, "setpicture 0");
    if(err != IRECV_E_SUCCESS)
    {
        fprintf(stderr, "ERROR: couldn't send command: %s\n", irecv_strerror(err));
        goto fail_close_device;
    }

    /* yesh~~ */
    err = edr_upload_epsw_component(client, epsw, manifest, "RestoreRamDisk");
    if(err != IRECV_E_SUCCESS)
    {
        fprintf(stderr, "ERROR: failed sending RestoreLogo to device: %s\n", irecv_strerror(err));
        goto fail_close_device;
    }

    err = irecv_send_command(client, "ramdisk");
    if(err != IRECV_E_SUCCESS)
    {
        fprintf(stderr, "ERROR: couldn't send command: %s\n", irecv_strerror(err));
        goto fail_close_device;
    }

    /* boot that bootie bitch up */
    err = edr_upload_epsw_component(client, epsw, manifest, "RestoreKernelCache");
    if(err != IRECV_E_SUCCESS)
    {
        fprintf(stderr, "ERROR: failed sending RestoreLogo to device: %s\n", irecv_strerror(err));
        goto fail_close_device;
    }

    err = irecv_send_command(client, "boot-args quiet loglevel=0 restore-ui");
    if(err != IRECV_E_SUCCESS)
    {
        fprintf(stderr, "ERROR: couldn't send command: %s\n", irecv_strerror(err));
        goto fail_close_device;
    }

    err = irecv_send_command(client, "bootx");
    if(err != IRECV_E_SUCCESS)
    {
        fprintf(stderr, "ERROR: couldn't send command: %s\n", irecv_strerror(err));
        goto fail_close_device;
    }

    /* and closing the libirecovery device */
    irecv_close(client);

    /**
     * The actual restore
     **/
    libusb_context *usb_ctx = NULL;
    if(libusb_init(&usb_ctx) != 0)
    {
        goto fail;
    }

    libusb_device_handle *restore_client = edr_wait_on_restore(usb_ctx);
    if(restore_client == NULL)
    {
        fprintf(stderr, "ERROR: Restore mode timeout\n");
        libusb_exit(usb_ctx);
        goto fail;
    }

    edr_restore_connection_t *connection = NULL;
    if(edr_restore_start_receiver(&connection, restore_client) != 0)
    {
        fprintf(stderr, "ERROR: couldn't start receiver\n");
        libusb_release_interface(restore_client, 0);
        libusb_close(restore_client);
        goto fail;
    }

    edr_restore_send_command(restore_client, "GetDeviceInfo");

    edr_restore_stop_receiver(&connection);

    zip_close(epsw);
    return 0;

fail_close_device:
    irecv_close(client);
fail:
    zip_close(epsw);
    return 1;
}
