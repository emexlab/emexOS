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

#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include "img4.h"

static size_t edr_der_length_size(size_t length)
{
    if(length < 128)
    {
        return 1;
    }

    size_t bytes = 0;
    while(length)
    {
        bytes++;
        length >>= 8;
    }

    return bytes + 1;
}

static uint8_t *edr_der_write_length(uint8_t *out,
                                      size_t length)
{
    if(length < 128)
    {
        *out++ = (uint8_t)length;
        return out;
    }

    size_t bytes = edr_der_length_size(length) - 1;
    *out++ = 0x80 | (uint8_t)bytes;
    for(size_t i = bytes; i > 0; i--)
    {
        *out++ = (uint8_t)(length >> ((i - 1) * 8));
    }

    return out;
}

uint8_t *edr_img4_stitch(const void *im4p,
                         size_t im4p_size,
                         const void *im4m,
                         size_t im4m_size,
                         size_t *img4_size)
{
    static const uint8_t magic[] = { 0x16, 0x04, 'I', 'M', 'G', '4' };
    if(!img4_size)
    {
        return NULL;
    }

    *img4_size = 0;
    if(!im4p || !im4m || !im4p_size || !im4m_size)
    {
        return NULL;
    }

    /* leave sufficient space for DER headers */
    if(im4p_size > SIZE_MAX - 64 ||
       im4m_size > SIZE_MAX - 64 - im4p_size)
    {
        return NULL;
    }

    size_t content_size = sizeof(magic) + im4p_size + 1 + edr_der_length_size(im4m_size) + im4m_size;
    size_t total = 1 + edr_der_length_size(content_size) + content_size;
    uint8_t *img4 = malloc(total);
    if(!img4)
    {
        return NULL;
    }

    uint8_t *out = img4;

    *out++ = 0x30;
    out = edr_der_write_length(out, content_size);

    memcpy(out, magic, sizeof(magic));
    out += sizeof(magic);

    /* original IM4P */
    memcpy(out, im4p, im4p_size);
    out += im4p_size;

    /* context specific constructed tag [0] */
    *out++ = 0xA0;
    out = edr_der_write_length(out, im4m_size);

    memcpy(out, im4m, im4m_size);

    *img4_size = total;
    return img4;
}
