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

#ifndef _DL_TLS_H
#define _DL_TLS_H

typedef struct {
    unsigned long int ti_module;
    unsigned long int ti_offset;
} tls_index;

extern void *__tls_get_addr(tls_index *ti);

#define TLS_TP_OFFSET       0
#define TLS_DTV_OFFSET      0

#define TLS_TPREL_VALUE(sym_map, sym) ((sym_map)->l_tls_offset + (sym)->st_value - TLS_TP_OFFSET)
#define TLS_DTPREL_VALUE(sym) ((sym)->st_value - TLS_DTV_OFFSET)

#define __TLS_GET_ADDR(__ti) (__tls_get_addr (__ti) - TLS_DTV_OFFSET)
#define TLS_DTV_UNALLOCATED ((void *) -1l)

#endif /* _DL_TLS_H */
