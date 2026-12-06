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

#ifndef EDEVICRESTORE_EPSW_H
#define EDEVICRESTORE_EPSW_H

#include <zip.h>
#include <plist/plist.h>

unsigned char *edr_epsw_extract_file(zip_t *epsw, const char *path, size_t *size, size_t limit);
plist_t edr_epsw_read_manifest(zip_t *epsw);
unsigned char *edr_epsw_extract_component(zip_t *epsw, plist_t manifest, const char *component, size_t *size);

#endif /* EDEVICRESTORE_EPSW_H */
