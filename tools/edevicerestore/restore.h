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
#include <libusb.h>
#include "epsw.h"

libusb_device_handle *edr_wait_on_restore(libusb_context *ctx);
int edr_restore_send(libusb_device_handle *client, const void *data, int size);

#endif /* EDEVICRESTORE_RESTORE_H */
