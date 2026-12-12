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
#include <stdbool.h>
#include <getopt.h>
#include "epsw.h"
#include "recovery.h"
#include "restore.h"
#include "log.h"
#include "tss.h"
#include "download.h"

enum: uint8_t {
    RM_COM, /* component */
    RM_CMD, /* command */

    RM_SUP, /* system image upload */
};

typedef struct {
    uint8_t type;
    const char *payload;
    const char *expected;
} restore_mode_step_t;

restore_mode_step_t recovery_mode_steps[] = {
    { RM_COM, "RestoreBootManifest" },
    { RM_CMD, "boot-manifest" },

    /* "'Let there be light.' That's, uh... God. I was quoting God." - Wheatley */
    { RM_COM, "RestoreLogo" },
    { RM_CMD, "setpicture 0" },

    /* yesh~~ */
    { RM_COM, "RestoreRamDisk" },
    { RM_CMD, "ramdisk" },

    /* boot that bootie bitch up */
    { RM_COM, "RestoreKernelCache" },
    { RM_CMD, "boot-args quiet loglevel=0 restore-ui" },
    { RM_CMD, "bootx" },
};

restore_mode_step_t restore_mode_steps[] = {
    /* revoveryd on linux needs these as base authorization */
    { RM_COM, "LLB" },
    { RM_COM, "eBoot" },
    { RM_COM, "BootLogo" },
    { RM_COM, "KernelCache" },

    /* kickstarting the show */
    { RM_CMD, "StartRestore ERASE", "OK Authorized" },

    /* NAND preparation */
    { RM_CMD, "PartitionNAND", "OK Partitioned" },
    { RM_CMD, "FormatNAND", "OK Formatted" },

    /* next we stage the firmware */
    { RM_CMD, "MountFirmware", "OK Mounted" },
    { RM_CMD, "InstallFirmware", "OK FirmwareStaged" },

    /* sending system image */
    { RM_SUP },

    /* reboot that bootie bitch */
    { RM_CMD, "FinishRestore", "OK Complete" },
    { RM_CMD, "Reboot", "OK Rebooting" },
};

#define RVM_STEPS   (sizeof(recovery_mode_steps) / sizeof(restore_mode_step_t))
#define RSM_STEPS   (sizeof(restore_mode_steps) / sizeof(restore_mode_step_t))

typedef struct {
    uint16_t cpid;
    uint8_t bdid;
    const char *product_type;
} edr_device_map_t;

static const edr_device_map_t edr_devices[] = {
    { 0x2500, 0x02, "EmexGeneric1,1" },
    { 0x09c4, 0x02, "EmexGeneric1,1" },
};

static const char *edr_identify_device(const struct irecv_device_info *info,
                                       char *chipset,
                                       size_t chipset_size)
{
    snprintf(chipset, chipset_size, "e26%04uap", (unsigned int)info->cpid);
    for(size_t i = 0; i < sizeof(edr_devices) / sizeof(edr_devices[0]); i++)
    {
        if(edr_devices[i].cpid == info->cpid &&
           edr_devices[i].bdid == info->bdid)
        {
            return edr_devices[i].product_type;
        }
    }
    return "Unknown";
}

int main(int argc, char *argv[])
{
    bool save_shsh = false, latest = false, automatic = false;
    bool download_only = false, list = false, no_restore = false;
    const char *build = NULL, *archive = NULL;
    char downloaded[128];

    static const struct option options[] = {
        { "save-shsh", no_argument, NULL, 's' },
        { "latest", no_argument, NULL, 'l' },
        { "yes", no_argument, NULL, 'y' },
        { "build", required_argument, NULL, 'b' },
        { "download-only", no_argument, NULL, 'd' },
        { "list", no_argument, NULL, 'L' },
        { "no-restore", no_argument, NULL, 'z' },
        { "help", no_argument, NULL, 'h' },
        { NULL, 0, NULL, 0 }
    };

    int opt;
    while((opt = getopt_long(argc, argv, "slyb:dLzh", options, NULL)) != -1)
    {
        switch(opt)
        {
            case 's':
                save_shsh = true;
                break;
            case 'l':
                latest = true;
                break;
            case 'y':
                automatic = true;
                break;
            case 'b':
                build = optarg;
                break;
            case 'd':
                download_only = true;
                break;
            case 'L':
                list = true;
                break;
            case 'z':
                no_restore = true;
                break;
            case 'h':
                printf("Usage: %s [options] <epsw archive>\n"
                       "  -l, --latest         Select signed firmware (download on demand)\n"
                       "  -y, --yes            Select newest published signed firmware\n"
                       "  -b, --build ID       Select a specific signed build\n"
                       "  -d, --download-only  Download only (DFU required)\n"
                       "  -L, --list           List published firmware (DFU required)\n"
                       "  -s, --save-shsh      Save SHSH2 blob\n"
                       "  -z, --no-restore     Do not restore and leave in recovery mode\n"
                       "  -h, --help           Show this help\n", argv[0]);
                return 0;
            default:
                return 1;
        }
    }

    if((latest && build) || (automatic && !latest) ||
       (list && (latest || build || download_only || save_shsh || no_restore)) ||
       (download_only && (!(latest || build) || no_restore)) ||
       ((latest || build || list) ? argc != optind : argc-optind != 1))
    {
        fprintf(stderr, "Invalid options, use --help\n");
        return 1;
    }

    if(!latest && !build && !list)
    {
        archive = argv[optind];
    }

    zip_t *epsw = NULL;
    plist_t manifest = NULL;
    edr_tss_t tss = {0};

    irecv_client_t client = NULL;
    const struct irecv_device_info *info = edr_wait_on_client(&client, 0);
    if(info == NULL)
    {
        edr_log(EDR_LOG_ERROR, "couldn't connect to the device");
        goto fail;
    }

    /* checking mode */
    int mode = 0;
    if(irecv_get_mode(client, &mode) != IRECV_E_SUCCESS)
    {
        edr_log(EDR_LOG_ERROR, "couldn't get the mode the device is in");
        goto fail_close_device;
    }

    if(mode != IRECV_K_DFU_MODE)
    {
        edr_log(EDR_LOG_ERROR, "your device is not in DFU mode, please reboot it into DFU mode");
        goto fail_close_device;
    }

    /* identification */
    char chipset[16];
    const char *product = edr_identify_device(info, chipset, sizeof(chipset));

    /* ladies and gentle man, we got em */
    edr_log(EDR_LOG_SUCCESS, "Found device in DFU mode");
    edr_log(EDR_LOG_INFO, "ECID: %llu", info->ecid);
    edr_log(EDR_LOG_INFO, "Identified device as %s, %s", chipset, product);

    if(list)
    {
        irecv_close(client);
        return edr_firmware_list(product) != 0;
    }

    if(latest || build)
    {
        uint64_t selected_ecid = info->ecid;
        irecv_close(client);
        client = NULL;
        if(edr_firmware_download(product, build, automatic, downloaded, sizeof(downloaded)) != 0)
        {
            goto fail;
        }
        if(download_only)
        {
            return 0;
        }
        archive = downloaded;
        info = edr_wait_on_client(&client, selected_ecid);
        if(!info || info->ecid != selected_ecid || irecv_get_mode(client, &mode) != IRECV_E_SUCCESS || mode != IRECV_K_DFU_MODE)
        {
            edr_log(EDR_LOG_ERROR, "Original device is no longer in DFU mode");
            goto fail_close_device;
        }
    }

    int zip_error = 0;
    epsw = zip_open(archive, ZIP_RDONLY, &zip_error);
    if(!epsw)
    {
        edr_log(EDR_LOG_ERROR, "couldn't open EPSW");
        goto fail_close_device;
    }

    manifest = edr_epsw_read_manifest(epsw);
    uint64_t manifest_version = 0;
    if(manifest) plist_get_uint_val(plist_dict_get_item(manifest, "ManifestVersion"), &manifest_version);
    if(!manifest || manifest_version != 2)
    {
        edr_log(EDR_LOG_ERROR, "Invalid or unsupported EPSW manifest");
        goto fail_close_device;
    }

    if(info->ap_nonce && info->ap_nonce_size > 0)
    {
        char nonce[info->ap_nonce_size * 3 + 1];
        size_t pos = 0;
        for(unsigned int i = 0; i < info->ap_nonce_size; i++)
        {
            pos += snprintf(nonce + pos, sizeof(nonce) - pos, "%02x%s", info->ap_nonce[i], i + 1 < info->ap_nonce_size ? " " : "");
        }
        edr_log(EDR_LOG_INFO, "Getting ApNonce in DFU mode... %s", nonce);
    }
    else
    {
        edr_log(EDR_LOG_WARNING, "Failed to get ApNonce");
    }

    if(!info->ap_nonce || info->ap_nonce_size != 32)
    {
        edr_log(EDR_LOG_ERROR, "Invalid ApNonce");
        goto fail_close_device;
    }

    uint8_t ap_nonce[32];
    memcpy(ap_nonce, info->ap_nonce, sizeof(ap_nonce));

    /*
     * going to ur door step and taking the key
     * from beneath your carpet >;3
     */
    edr_log(EDR_LOG_INFO, "Requesting TSS authorization...");
    if(edr_tss_request(&tss, epsw, manifest, info->ecid, ap_nonce, save_shsh) != 0)
    {
        goto fail_close_device;
    }

    /**
     * SecureROM -> Recovery Mode
     **/
    irecv_error_t err = edr_upload_epsw_component(client, epsw, manifest, &tss, "eBSS");
    if(err != IRECV_E_SUCCESS)
    {
        edr_log(EDR_LOG_ERROR, "failed sending eBSS to device: %s", irecv_strerror(err));
        goto fail_close_device;
    }

    irecv_close(client);
    info = edr_wait_on_client(&client, info->ecid);
    if(info == NULL)
    {
        edr_log(EDR_LOG_ERROR, "couldn't connect to the device");
        goto fail;
    }

    err = edr_upload_epsw_component(client, epsw, manifest, &tss, "eBEC");
    if(err != IRECV_E_SUCCESS)
    {
        edr_log(EDR_LOG_ERROR, "failed sending eBEC to device: %s", irecv_strerror(err));
        goto fail_close_device;
    }

    irecv_close(client);
    edr_log(EDR_LOG_INFO, "Waiting for device to enter Recovery mode...");
    info = edr_wait_on_client(&client, info->ecid);
    if(info == NULL)
    {
        edr_log(EDR_LOG_ERROR, "couldn't connect to the device");
        goto fail;
    }

    /* checking if device sits in Recovery Mode */
    if(irecv_get_mode(client, &mode) != IRECV_E_SUCCESS)
    {
        edr_log(EDR_LOG_ERROR, "couldn't get the mode the device is in");
        goto fail_close_device;
    }

    if(mode < IRECV_K_RECOVERY_MODE_1 ||
       mode > IRECV_K_RECOVERY_MODE_4)
    {
        edr_log(EDR_LOG_ERROR, "your device is not in Recovery mode, please reboot it into DFU mode and try again");
        goto fail_close_device;
    }
    edr_log(EDR_LOG_SUCCESS, "Found device in Recovery mode");

    /* now we gotta need this */
    edr_log(EDR_LOG_INFO, "Recovery Mode Environment:");
    char *value = NULL;

    /* reporting to use in what environment we are in */
    err = irecv_getenv(client, "build-version", &value);
    if(err == IRECV_E_SUCCESS)
    {
        edr_log(EDR_LOG_INFO, "eBoot build-version=%s", value);
        free(value);
    }
    else
    {
        edr_log(EDR_LOG_ERROR, "couldn't get build-version env: %s", irecv_strerror(err));
        goto fail_close_device;
    }

    value = NULL;
    err = irecv_getenv(client, "build-style", &value);
    if(err == IRECV_E_SUCCESS)
    {
        edr_log(EDR_LOG_INFO, "eBoot build-style=%s", value);
        free(value);
    }
    else
    {
        edr_log(EDR_LOG_ERROR, "couldn't get build-style env: %s", irecv_strerror(err));
        goto fail_close_device;
    }

    if(no_restore)
    {
        edr_log(EDR_LOG_INFO, "Device is now in recovery mode. Leaving as requested.");
        irecv_close(client);
        edr_tss_free(&tss);
        plist_free(manifest);
        zip_close(epsw);
        return 0;
    }

    /**
     * Recovery Mode -> Restore Mode
     **/
    for(uint8_t i = 0; i < RVM_STEPS; i++)
    {
        if(recovery_mode_steps[i].type == RM_COM)
        {
            err = edr_upload_epsw_component(client, epsw, manifest, &tss, recovery_mode_steps[i].payload);
            if(err != IRECV_E_SUCCESS)
            {
                edr_log(EDR_LOG_ERROR, "failed sending component '%s' to device: %s", recovery_mode_steps[i].payload, irecv_strerror(err));
                goto fail_close_device;
            }
        }
        else if(recovery_mode_steps[i].type == RM_CMD)
        {
            err = irecv_send_command(client, recovery_mode_steps[i].payload);
            if(err != IRECV_E_SUCCESS)
            {
                edr_log(EDR_LOG_ERROR, "couldn't send command '%s': %s", recovery_mode_steps[i].payload, irecv_strerror(err));
                goto fail_close_device;
            }
        }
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
        edr_log(EDR_LOG_ERROR, "Restore mode timeout");
        libusb_exit(usb_ctx);
        goto fail;
    }

    for(uint8_t i = 0; i < RSM_STEPS; i++)
    {
        if(restore_mode_steps[i].type == RM_COM)
        {
            int err = edr_restore_upload_epsw_component(restore_client, epsw, manifest, &tss, restore_mode_steps[i].payload);
            if(err != LIBUSB_SUCCESS)
            {
                edr_log(EDR_LOG_ERROR, "failed sending component '%s' to device: %s", restore_mode_steps[i].payload, libusb_error_name(err));
                goto fail_close_restore;
            }
        }
        else if(restore_mode_steps[i].type == RM_CMD)
        {
            if(edr_restore_command(restore_client, restore_mode_steps[i].payload, restore_mode_steps[i].expected) != 0)
            {
                edr_log(EDR_LOG_ERROR, "couldn't send command '%s'", restore_mode_steps[i].payload);
                goto fail_close_restore;
            }
        }
        else if(restore_mode_steps[i].type == RM_SUP)
        {
            if(edr_restore_upload_system(restore_client, epsw, manifest, &tss) != 0)
            {
                edr_log(EDR_LOG_ERROR, "failed sending system");
                goto fail_close_restore;
            }
        }
    }

    edr_log(EDR_LOG_SUCCESS, "DONE");

    plist_free(manifest);
    zip_close(epsw);
    return 0;

fail_close_restore:
    libusb_close(restore_client);
    goto fail;

fail_close_device:
    if(client)
    {
        irecv_close(client);
    }
fail:
    if(manifest)
    {
        plist_free(manifest);
    }
    if(epsw)
    {
        zip_close(epsw);
    }
    return 1;
}
