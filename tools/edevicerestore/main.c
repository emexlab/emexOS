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
#include <libusb.h>

#define EDR_RESTORE_VID 0xe640
#define EDR_RESTORE_PID 0x0004
#define EDR_RESTORE_OUT 0x01
#define EDR_RESTORE_IN  0x82

#define EDR_USB_TIMEOUT 5000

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

/** extraction code **/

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

static plist_t edr_epsw_read_manifest(zip_t *epsw)
{
    size_t size = 0;

    unsigned char *buffer = edr_epsw_extract_file(epsw, "BuildManifest.plist", &size, 1024 * 1024);
    if(buffer == NULL)
    {
        return NULL;
    }

    plist_t manifest = NULL;
    plist_from_memory((const char *)buffer, (uint32_t)size, &manifest, NULL);

    free(buffer);
    return manifest;
}

static unsigned char *edr_epsw_extract_component(zip_t *epsw,
                                                 plist_t manifest,
                                                 const char *component,
                                                 size_t *size)
{
    plist_t entries = plist_dict_get_item(manifest, "Manifest");
    plist_t entry = plist_dict_get_item(entries, component);

    if(entry == NULL)
    {
        fprintf(stderr, "ERROR: missing component %s\n", component);
        return NULL;
    }

    char *path = NULL;
    plist_get_string_val(plist_dict_get_item(entry, "Path"), &path);
    if(path == NULL)
    {
        return NULL;
    }

    uint64_t expected_size = 0;
    plist_get_uint_val(plist_dict_get_item(entry, "Size"), &expected_size);
    printf("Extracting %s (%s)...\n", component, path);

    unsigned char *buffer = edr_epsw_extract_file(epsw, path, size, 512UL * 1024 * 1024);

    free(path);
    if(buffer == NULL)
    {
        return NULL;
    }

    if(*size != expected_size)
    {
        free(buffer);
        return NULL;
    }

    unsigned char digest[SHA256_DIGEST_LENGTH];
    SHA256(buffer, *size, digest);
    char *expected_digest = NULL;
    uint64_t digest_size = 0;

    plist_get_data_val(plist_dict_get_item(entry, "SHA256"), &expected_digest, &digest_size);

    if(expected_digest == NULL || digest_size != SHA256_DIGEST_LENGTH || memcmp(digest, expected_digest, SHA256_DIGEST_LENGTH) != 0)
    {
        fprintf(stderr, "ERROR: checksum mismatch for %s\n", component);
        free(expected_digest);
        free(buffer);
        return NULL;
    }

    free(expected_digest);
    return buffer;
}

static irecv_error_t edr_upload_epsw_component(irecv_client_t client,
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

/* USB is horrible */
static libusb_device_handle *edr_wait_on_restore(libusb_context *ctx)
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

    zip_close(epsw);
    return 0;

fail_close_device:
    irecv_close(client);
fail:
    zip_close(epsw);
    return 1;
}
