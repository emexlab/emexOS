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

#ifndef EDEVICRESTORE_TSS_H
#define EDEVICRESTORE_TSS_H

/* TATSUUUU =3c */

#include <stdint.h>
#include <stdbool.h>
#include "epsw.h"

typedef struct {
    uint8_t *boot_ticket;
    size_t boot_ticket_size;

    uint8_t *restore_ticket;
    size_t restore_ticket_size;

    uint8_t *boot_manifest;
    size_t boot_manifest_size;
} edr_tss_t;

int edr_tss_request(edr_tss_t *tss, zip_t *epsw, plist_t manifest, uint64_t ecid, const uint8_t nonce[32], bool save_shsh);
void edr_tss_free(edr_tss_t *tss);
uint8_t *edr_tss_personalize(const edr_tss_t *tss, zip_t *epsw, plist_t manifest, const char *component, size_t *size);

#endif /* EDEVICRESTORE_TSS_H */
