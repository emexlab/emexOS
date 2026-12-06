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

#ifndef EDEVICRESTORE_RECOVERY_H
#define EDEVICRESTORE_RECOVERY_H

#include <stdint.h>
#include <libirecovery.h>
#include "epsw.h"
#include "tss.h"

typedef uint64_t edevice_ecid_t;

const struct irecv_device_info *edr_wait_on_client(irecv_client_t *client, edevice_ecid_t ecid);
irecv_error_t edr_upload_img4_payload(irecv_client_t client, const char *img4_path);
irecv_error_t edr_upload_epsw_component(irecv_client_t client, zip_t *epsw, plist_t manifest, const edr_tss_t *tss, const char *component);

#endif /* EDEVICRESTORE_RECOVERY_H */
