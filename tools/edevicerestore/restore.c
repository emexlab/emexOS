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
#include <stdbool.h>
#include <string.h>
#include <errno.h>
#include "restore.h"
#include "log.h"

#define EDR_RESTORE_VID 0xe640
#define EDR_RESTORE_PID 0x0004
#define EDR_RESTORE_OUT 0x01
#define EDR_RESTORE_IN  0x82

#define EDR_CHUNK_SIZE (1024 * 1024) /* 1 MiB */

#define EDR_USB_TIMEOUT 5000

/* USB is horrible~ */
libusb_device_handle *edr_wait_on_restore(libusb_context *ctx)
{
    edr_log(EDR_LOG_INFO, "Waiting for device to enter Restore mode...");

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
                edr_log(EDR_LOG_SUCCESS, "Found device in Restore mode");
                return device;
            }

            edr_log(EDR_LOG_ERROR, "%s", libusb_error_name(err));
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

int edr_restore_receive(libusb_device_handle *client,
                        void *buffer,
                        int size,
                        int *received)
{
    *received = 0;

    return libusb_bulk_transfer(client, EDR_RESTORE_IN, buffer, size, received, EDR_USB_TIMEOUT);
}

int edr_restore_receive_response(libusb_device_handle *client,
                                 const char *expected)
{
    unsigned char buffer[4096];
    char line[4096];
    size_t offset = 0;

    for(;;)
    {
        int received = 0;
        int err = libusb_bulk_transfer(client, EDR_RESTORE_IN, buffer, sizeof(buffer), &received, 30000);
        if(err != LIBUSB_SUCCESS)
        {
            edr_log(EDR_LOG_ERROR, "%s", libusb_error_name(err));
            return err;
        }

        for(int i = 0; i < received; i++)
        {
            if(buffer[i] == '\r')
            {
                continue;
            }

            if(buffer[i] != '\n')
            {
                if(offset >= sizeof(line) - 1)
                {
                    return LIBUSB_ERROR_OVERFLOW;
                }

                line[offset++] = buffer[i];
                continue;
            }

            line[offset] = '\0';
            offset = 0;

            if(strncmp(line, "Progress VerifySystem ", 22) == 0)
            {
                uint64_t done = 0;
                uint64_t total = 0;

                if(sscanf(line, "Progress VerifySystem %" SCNu64 " %" SCNu64, &done, &total) == 2 && total > 0 && done <= total)
                {
                    double progress = (double)done / (double)total * 100.0;
                    edr_log_progress(NULL, progress);
                    if(done == total)
                    {
                        printf("\n");
                    }
                }

                continue;
            }

            /* hell naw, this spaghetti code is awful */
            if(strncmp(line, "OK Verified ", 12) == 0)
            {
                edr_log(EDR_LOG_SUCCESS, "Verified %s", line + 12);
                goto skip_log;
            }
            if(strcmp(line, "OK Authorized") == 0)
            {
                edr_log(EDR_LOG_SUCCESS, "Restore authorized");
                goto skip_log;
            }
            if(strcmp(line, "Log Partitioning NAND") == 0)
            {
                edr_log(EDR_LOG_INFO, "Creating partition map...");
                goto skip_log;
            }
            if(strcmp(line, "OK Formatted") == 0)
            {
                edr_log(EDR_LOG_SUCCESS, "Filesystems created");
                goto skip_log;
            }
            else if(strcmp(line, "OK Mounted") == 0)
            {
                edr_log(EDR_LOG_SUCCESS, "Filesystems mounted");
                goto skip_log;
            }
            else if(strncmp(line, "Log Installing ", 15) == 0)
            {
                edr_log(EDR_LOG_INFO, "Installing %s...", line + 15);
                goto skip_log;
            }
            else if(strcmp(line, "OK FirmwareStaged") == 0)
            {
                edr_log(EDR_LOG_SUCCESS, "Firmware installed successfully");
                goto skip_log;
            }
            else if(strcmp(line, "OK Partitioned") == 0)
            {
                edr_log(EDR_LOG_SUCCESS, "Partition map created");
                goto skip_log;
            }
            else if(strcmp(line, "Log Formatting Firmware and Data") == 0)
            {
                edr_log(EDR_LOG_INFO, "Creating filesystems (%s and %s)...", "Firmware", "Data");
                goto skip_log;
            }
            else if(strcmp(line, "Log Flushing filesystem") == 0)
            {
                edr_log(EDR_LOG_INFO, "Flushing filesystem...");
                goto skip_log;
            }
            else if(strcmp(line, "Log Filesystem synced") == 0)
            {
                edr_log(EDR_LOG_SUCCESS, "Filesystem synchronized");
                goto skip_log;
            }
            else if(strcmp(line, "Log Filesystem cache flushed") == 0)
            {
                edr_log(EDR_LOG_SUCCESS, "Filesystem cache flushed");
                goto skip_log;
            }
            else if(strcmp(line, "Log Verifying filesystem") == 0)
            {
                edr_log(EDR_LOG_INFO, "Verifying filesystem...");
                goto skip_log;
            }
            else if(strcmp(line, "OK SystemVerified") == 0)
            {
                edr_log(EDR_LOG_SUCCESS, "Filesystem verified");
                goto skip_log;
            }
            else if(strcmp(line, "OK Complete") == 0)
            {
                edr_log(EDR_LOG_SUCCESS, "Status: %s", "Restore Finished");
                goto skip_log;
            }
            else if(strcmp(line, "OK Rebooting") == 0)
            {
                edr_log(EDR_LOG_SUCCESS, "Rebooting device");
                goto skip_log;
            }
            else if(strcmp(line, "Log Initializing Data volume") == 0)
            {
                edr_log(EDR_LOG_SUCCESS, "Initializing Data volume");
                goto skip_log;
            }
            else if(strcmp(line, "Log Committing BootNonce") == 0)
            {
                edr_log(EDR_LOG_INFO, "Committing BootNonce");
                goto skip_log;
            }

            if(strncmp(line, "OK Ready", 8) == 0)
            {
                return LIBUSB_SUCCESS;
            }

            edr_log(EDR_LOG_DEBUG, "%s", line);

        skip_log:
            if(strncmp(line, "Progress ", 9) == 0 ||
               strncmp(line, "Log ", 4) == 0)
            {
                continue;
            }

            if(strncmp(line, "OK ", 3) != 0)
            {
                return LIBUSB_ERROR_OTHER;
            }

            if(expected && strcmp(line, expected) != 0)
            {
                return LIBUSB_ERROR_OTHER;
            }

            if(i + 1 != received)
            {
                return LIBUSB_ERROR_OTHER;
            }

            return LIBUSB_SUCCESS;
        }
    }
}

int edr_restore_send_payload(libusb_device_handle *client,
                             const char *key,
                             const void *payload,
                             size_t size)
{
    char command[256];
    char expected[256];

    snprintf(command, sizeof(command), "SendPayload %s %zu", key, size);

    int err = edr_restore_send_command(client, command);
    if(err != LIBUSB_SUCCESS)
    {
        return err;
    }

    err = edr_restore_receive_response(client, "OK Ready");
    if(err != LIBUSB_SUCCESS)
    {
        return err;
    }

    edr_log(EDR_LOG_INFO, "Sending %s (%zu bytes)...", key, size);
    fflush(stdout);

    size_t sent = 0;

    while(sent < size)
    {
        int chunk = size - sent > 32768 ? 32768 : (int)(size - sent);
        err = edr_restore_send(client, (const unsigned char *)payload + sent, chunk);
        if(err != LIBUSB_SUCCESS)
        {
            fflush(stdout);
            printf("\n");
            edr_log(EDR_LOG_ERROR, "Transfer failed at %zu/%zu: %s", sent, size, libusb_error_name(err));
            return err;
        }

        sent += chunk;

        double progress = (double)sent / (double)size * 100.0;
        edr_log_progress("Uploading", progress);
    }

    printf("\n");
    edr_log(EDR_LOG_INFO, "Waiting for %s verification...", key);
    fflush(stdout);

    snprintf(expected, sizeof(expected), "OK Verified %s", key);
    return edr_restore_receive_response(client, expected);
}

int edr_restore_upload_epsw_component(libusb_device_handle *client,
                                      zip_t *epsw,
                                      plist_t manifest,
                                      const edr_tss_t *tss,
                                      const char *component)
{
    size_t size = 0;
    unsigned char *payload = edr_tss_personalize(tss, epsw, manifest, component, &size);
    if(payload == NULL)
    {
        edr_log(EDR_LOG_ERROR, "couldn't extract %s", component);
        return LIBUSB_ERROR_OTHER;
    }
    int err = edr_restore_send_payload(client, component, payload, size);
    free(payload);
    return err;
}

int edr_restore_send_system(libusb_device_handle *client,
                            const void *prefix,
                            size_t prefix_size,
                            const void *tail,
                            size_t tail_size,
                            const void *filesystem,
                            size_t filesystem_size)
{
    char command[256];

    snprintf(command, sizeof(command), "SendSystem %zu %zu %zu", prefix_size, tail_size, filesystem_size);
    int err = edr_restore_command(client, command, "OK ReadyMetadata");
    if(err != LIBUSB_SUCCESS)
    {
        return err;
    }

    err = edr_restore_send(client, prefix, (int)prefix_size);
    if(err != LIBUSB_SUCCESS)
    {
        return err;
    }

    err = edr_restore_send(client, tail, (int)tail_size);
    if(err != LIBUSB_SUCCESS)
    {
        return err;
    }

    err = edr_restore_receive_response(client, "OK ReadyFilesystem");
    if(err != LIBUSB_SUCCESS)
    {
        return err;
    }

    edr_log(EDR_LOG_INFO, "Sending filesystem now...");

    err = edr_restore_send_payload_data(client, filesystem, filesystem_size, false);
    if(err != LIBUSB_SUCCESS)
    {
        return err;
    }

    edr_log(EDR_LOG_SUCCESS, "Done sending filesystem");

    return edr_restore_receive_response(client, "OK SystemVerified");
}

static int edr_der_header(const unsigned char *data,
                          size_t size,
                          size_t *offset,
                          unsigned char tag,
                          size_t *length)
{
    if(*offset > size || size - *offset < 2)
    {
        return -1;
    }

    if(data[(*offset)++] != tag)
    {
        return -1;
    }

    size_t len = data[(*offset)++];
    if(len & 0x80)
    {
        size_t count = len & 0x7f;

        if(count == 0 || count > sizeof(size_t) ||
           count > size - *offset || data[*offset] == 0)
        {
            return -1;
        }

        len = 0;

        while(count--)
        {
            len = (len << 8) | data[(*offset)++];
        }

        if(len < 128)
        {
            return -1;
        }
    }

    if(len > size - *offset)
    {
        return -1;
    }

    *length = len;
    return 0;
}

static int edr_der_label(const unsigned char *data,
                         size_t size,
                         size_t *offset,
                         const char *expected)
{
    size_t length = 0;
    if(edr_der_header(data, size, offset, 0x16, &length) != 0)
    {
        return -1;
    }

    if(expected && (length != strlen(expected) ||
       memcmp(data + *offset, expected, length) != 0))
    {
        return -1;
    }

    *offset += length;
    return 0;
}

int edr_restore_send_payload_data(libusb_device_handle *client,
                                  const void *payload,
                                  size_t size,
                                  bool show_uploading)
{
    size_t sent = 0;
    while(sent < size)
    {

        int chunk = size - sent > EDR_CHUNK_SIZE ? EDR_CHUNK_SIZE : (int)(size - sent);
        int err = edr_restore_send(client, (const unsigned char *)payload + sent, chunk);
        if(err != LIBUSB_SUCCESS)
        {
            printf("\n");
            edr_log(EDR_LOG_ERROR, "USB transfer failed: %s", libusb_error_name(err));
            return err;
        }

        sent += chunk;

        double progress = (double)sent / (double)size * 100.0;
        edr_log_progress(show_uploading ? "Uploading" : NULL, progress);
    }
    printf("\n");

    return LIBUSB_SUCCESS;
}

int edr_restore_upload_system(libusb_device_handle *client,
                              zip_t *epsw,
                              plist_t manifest,
                              const edr_tss_t *tss)
{
    size_t size = 0;

    unsigned char *payload = edr_tss_personalize(tss, epsw, manifest, "System", &size);
    if(payload == NULL)
    {
        edr_log(EDR_LOG_ERROR, "couldn't extract System");
        return LIBUSB_ERROR_OTHER;
    }

    size_t offset = 0;
    size_t length = 0;
    size_t raw_size = 0;

    int err = LIBUSB_ERROR_OTHER;

    /* IMG4 outer sequence */
    if(edr_der_header(payload, size, &offset, 0x30, &length) != 0 ||
       length != size - offset)
    {
        goto invalid;
    }

    if(edr_der_label(payload, size, &offset, "IMG4") != 0)
    {
        goto invalid;
    }

    /* IM4P sequence */
    if(edr_der_header(payload, size, &offset, 0x30, &length) != 0)
    {
        goto invalid;
    }

    size_t im4p_end = offset + length;

    if(edr_der_label(payload, im4p_end, &offset, "IM4P") != 0 ||
       edr_der_label(payload, im4p_end, &offset, "syst") != 0 ||
       edr_der_label(payload, im4p_end, &offset, NULL) != 0)
    {
        goto invalid;
    }

    /* Raw ext4 filesystem */
    if(edr_der_header(payload, im4p_end, &offset, 0x04, &raw_size) != 0)
    {
        goto invalid;
    }

    size_t prefix_size = offset;
    size_t tail_size = size - im4p_end;

    if(raw_size == 0 ||
       raw_size > 2ULL * 1024 * 1024 * 1024 ||
       raw_size % 4096 != 0 ||
       raw_size != im4p_end - offset ||
       prefix_size > 65536 ||
       tail_size == 0 ||
       tail_size > 65536)
    {
        goto invalid;
    }

    err = edr_restore_send_system(client, payload, prefix_size, payload + im4p_end, tail_size, payload + prefix_size, raw_size);

    free(payload);
    return err;

invalid:
    edr_log(EDR_LOG_ERROR, "invalid System IMG4");
    free(payload);
    return LIBUSB_ERROR_OTHER;
}
