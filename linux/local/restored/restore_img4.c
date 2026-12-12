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
#include <string.h>
#include "restore_img4.h"
#include <libimg4pq/der.h>
#include <libimg4pq/img4.h>
#include <openssl/crypto.h>
#include <string.h>

#define SHAKE256_RATE 136

#define DIGEST EMEX64_IM4M_DIGEST_SIZE
#define FCC(s) (((uint32_t)(uint8_t)(s)[0] << 24) | ((uint32_t)(uint8_t)(s)[1] << 16) | ((uint32_t)(uint8_t)(s)[2] << 8) | (uint8_t)(s)[3])

static inline uint64_t load64(const uint8_t *p)
{
    uint64_t v;
    __builtin_memcpy(&v, p, sizeof(v));
    return v;
}

static inline void keccakf1600(uint64_t a[25])
{
    __asm__ __volatile__(
        "keccakf1600 %0"
        :
        : "r"(a)
        : "memory"
    );
}

void shake256(uint8_t *out,
              size_t outlen,
              const uint8_t *in,
              size_t inlen)
{
    uint64_t state[25] = { 0 };

    while(inlen >= SHAKE256_RATE)
    {
        for(unsigned i = 0; i < 17; i++)
        {
            state[i] ^= load64(in + i * 8);
        }

        keccakf1600(state);

        in += SHAKE256_RATE;
        inlen -= SHAKE256_RATE;
    }

    uint8_t *bytes = (uint8_t *)state;
    for(size_t i = 0; i < inlen; i++)
    {
        bytes[i] ^= in[i];
    }

    bytes[inlen] ^= 0x1F;
    bytes[SHAKE256_RATE - 1] ^= 0x80;
    keccakf1600(state);
    while(outlen)
    {
        size_t n = outlen < SHAKE256_RATE ? outlen : SHAKE256_RATE;
        memcpy(out, state, n);
        out += n;
        outlen -= n;
        if(outlen)
        {
            keccakf1600(state);
        }
    }
}

static int shake(uint8_t out[DIGEST],
                 const struct der *e)
{
    shake256(out, DIGEST, e->element, e->element_size);
    return 0;
}

static int label(const struct der *e, uint32_t name)
{
    uint8_t b[4] = {name >> 24, name >> 16, name >> 8, name};
    return e->cls == DER_UNIVERSAL && !e->constructed && e->tag == DER_IA5_STRING && der_is(e, b, sizeof(b));
}

static int property(const struct der *e,
                    uint32_t *name,
                    struct der *value)
{
    struct der_list list, fields;
    struct der seq, key;
    if(e->cls != DER_PRIVATE || !e->constructed)
    {
        return -1;
    }
    der_open(e, &list);
    if(der_expect(&list, DER_UNIVERSAL, 1, DER_SEQUENCE, &seq) || !der_end(&list))
    {
        return -1;
    }
    der_open(&seq, &fields);
    if(der_next(&fields, &key) != 1 || !label(&key, e->tag) || der_next(&fields, value) != 1 || !der_end(&fields))
    {
        return -1;
    }
    *name = e->tag;
    return 0;
}

static int property_set(const struct der *e,
                        uint32_t *name,
                        struct der *value)
{
    return property(e, name, value) || value->cls != DER_UNIVERSAL || !value->constructed || value->tag != DER_SET ? -1 : 0;
}

static int octets(const struct der *e,
                  size_t n)
{
    return e->cls == DER_UNIVERSAL && !e->constructed && e->tag == DER_OCTET_STRING && e->length == n;
}

static int check_device(const struct der *set,
                        const struct emex64_img4_device *device)
{
    struct der_list list;
    struct der e, v;
    uint32_t name;
    unsigned seen = 0;
    int got;
    der_open(set, &list);
    while((got = der_next(&list, &e)) == 1)
    {
        unsigned bit;
        uint64_t num;

        if(property(&e, &name, &v))
        {
            return -1;
        }
        if(name == FCC("CHIP"))
        {
            bit = 1;
        }
        else if(name == FCC("BORD"))
        {
            bit = 2;
        }
        else if(name == FCC("ECID"))
        {
            bit = 4;
        }
        else if(name == FCC("BNCH"))
        {
            bit = 8;
        }
        else if(name == FCC("CEPO"))
        {
            bit = 16;
        }
        else
        {
            continue;
        }

        if(seen & bit)
        {
            return -1;
        }

        seen |= bit;
        if(bit == 8)
        {
            if(!octets(&v, sizeof(device->nonce_hash)))
            {
                fprintf(stderr, "IMG4: Invalid BNCH format\n");
                return -1;
            }

            if(CRYPTO_memcmp(v.content, device->nonce_hash, sizeof(device->nonce_hash)))
            {
                fprintf(stderr, "IMG4: BNCH mismatch\n");

                fprintf(stderr, "Manifest BNCH: ");
                for(size_t i = 0; i < sizeof(device->nonce_hash); i++)
                {
                    fprintf(stderr, "%02x", v.content[i]);
                }

                fprintf(stderr, "\nDevice BNCH: ");
                for(size_t i = 0; i < sizeof(device->nonce_hash); i++)
                {
                    fprintf(stderr, "%02x", device->nonce_hash[i]);
                }

                fprintf(stderr, "\n");
                return -1;
            }

            continue;
        }

        if(der_uint64(&v, &num))
        {
            return -1;
        }

        if((bit == 1 && (num != device->chip && (num == 0x09c4 && num != IMG4_CHIP))) ||
           (bit == 2 && num != device->board) ||
           (bit == 4 && num != device->ecid) ||
           (bit == 16 && num < device->epoch))
        {
            return -1;
        }
    }

    return got == 0 && seen == 31 ? 0 : -1;
}

static int get_digest(const struct der *set,
                      const uint8_t **digest)
{
    struct der_list list;
    struct der e, v;
    uint32_t name;
    int got;
    *digest = NULL;
    der_open(set, &list);
    while((got = der_next(&list, &e)) == 1)
    {
        if(property(&e, &name, &v))
        {
            return -1;
        }
        if(name == FCC("DGST"))
        {
            if(*digest || !octets(&v, DIGEST))
            {
                return -1;
            }
            *digest = v.content;
        }
    }
    return got == 0 && *digest ? 0 : -1;
}

static int manifest_digest(const struct der *im4m,
                           uint32_t wanted,
                           const struct emex64_img4_device *device,
                           uint8_t expected[64])
{
    struct der e, body, set, entry;
    struct der_list fields, items;
    uint64_t version;
    uint32_t name;
    const uint8_t *digest = NULL;
    unsigned seen_device = 0, seen_image = 0;
    int got;

    der_open(im4m, &fields);
    if(der_next(&fields, &e) != 1 || !label(&e, FCC("IM4M")) || der_expect(&fields, DER_UNIVERSAL, 0, DER_INTEGER, &e) ||
       der_uint64(&e, &version) || version != 0 || der_expect(&fields, DER_UNIVERSAL, 1, DER_SET, &body) ||
       der_expect(&fields, DER_UNIVERSAL, 0, DER_OCTET_STRING, &e) || e.length != 4627 || der_expect(&fields, DER_UNIVERSAL, 1, DER_SEQUENCE, &e) ||
       !e.length || !der_end(&fields))
    {
        return -1;
    }

    der_open(&body, &items);
    if(der_next(&items, &e) != 1 || property_set(&e, &name, &set) || name != FCC("MANB") || !der_end(&items))
    {
        return -1;
    }

    der_open(&set, &items);
    while((got = der_next(&items, &e)) == 1)
    {
        if(property_set(&e, &name, &entry))
        {
            return -1;
        }
        if(name == FCC("MANP"))
        {
            if(seen_device++ || check_device(&entry, device))
            {
                return -1;
            }
        }
        else if(name == wanted)
        {
            if(seen_image++ || get_digest(&entry, &digest))
            {
                return -1;
            }
        }
    }
    if(got != 0 || !seen_device || !seen_image || !digest)
    {
        return -1;
    }

    memcpy(expected, digest, 64);
    return 0;
}

int restore_img4_verify(const uint8_t *file,
                        size_t size,
                        const char type[4],
                        const uint8_t pin[DIGEST],
                        const struct emex64_img4_device *device)
{
    /* a ton of crypto blah bwahh >W< */

    struct der outer, im4p, im4m, ctx, e;
    struct der_list list, fields;
    uint8_t hash[DIGEST];
    uint32_t wanted = FCC(type);
    int got;

    if(der_read(file, size, &outer) || outer.element_size != size || outer.cls != DER_UNIVERSAL || !outer.constructed || outer.tag != DER_SEQUENCE)
    {
        return -1;
    }

    der_open(&outer, &list);
    if(der_next(&list, &e) != 1 || !label(&e, FCC("IMG4")) || der_expect(&list, DER_UNIVERSAL, 1, DER_SEQUENCE, &im4p) || der_expect(&list, DER_CONTEXT, 1, 0, &ctx) || !der_end(&list))
    {
        return -1;
    }
    der_open(&ctx, &fields);
    if(der_expect(&fields, DER_UNIVERSAL, 1, DER_SEQUENCE, &im4m) || !der_end(&fields))
    {
        return -1;
    }
    if(shake(hash, &im4m))
    {
        fprintf(stderr, "IMG4: SHAKE256 failed\n");
        return -1;
    }
    if(CRYPTO_memcmp(hash, pin, DIGEST))
    {
        fprintf(stderr, "IMG4: Installation IM4M digest mismatch\n");
        return -1;
    }

    der_open(&im4p, &fields);
    if(der_next(&fields, &e) != 1 || !label(&e, FCC("IM4P")) ||
       der_next(&fields, &e) != 1 || !label(&e, wanted) ||
       der_expect(&fields, DER_UNIVERSAL, 0, DER_IA5_STRING, &e) ||
       der_expect(&fields, DER_UNIVERSAL, 0, DER_OCTET_STRING, &e) || !e.length)
    {
        return -1;
    }
    got = der_next(&fields, &e);
    if(got < 0 || (got == 1 && (e.cls != DER_UNIVERSAL || e.constructed || e.tag != DER_OCTET_STRING || !der_end(&fields))))
    {
        return -1;
    }

    uint8_t expected[64];
    if(manifest_digest(&im4m, wanted, device, expected))
    {
        return -1;
    }

    if(shake(hash, &im4p))
    {
        fprintf(stderr, "IMG4: IM4P hashing failed\n");
        return -1;
    }

    if(CRYPTO_memcmp(hash, expected, DIGEST))
    {
        fprintf(stderr, "IMG4: IM4P payload digest mismatch\n");
        return -1;
    }

    fprintf(stderr, "IMG4: Payload authorized\n");
    return 0;
}

static int hdr(const uint8_t *p,
               size_t n,
               size_t *at,
               uint8_t tag,
               uint64_t *len)
{
    if(*at >= n || p[(*at)++] != tag || *at >= n)
    {
        return -1;
    }

    unsigned b = p[(*at)++];
    if(b < 128)
    {
        *len = b; return 0;
    }

    unsigned count = b & 127;
    if(!count || count > 8 || count > n - *at || !p[*at])
    {
        return -1;
    }

    *len = 0;
    while(count--)
    {
        *len = (*len << 8) | p[(*at)++];
    }

    return *len < 128 ? -1 : 0;
}

static int small(const uint8_t *p,
                 size_t n,
                 size_t *at,
                 const char *value)
{
    uint64_t len;
    if(hdr(p, n, at, 0x16, &len) || len > n - *at || (value && (len != strlen(value) || memcmp(p + *at, value, (size_t)len))))
    {
        return -1;
    }
    *at += (size_t)len;
    return 0;
}

int restore_system_metadata(const uint8_t *prefix,
                            size_t pn,
                            const uint8_t *tail,
                            size_t tn,
                            uint64_t raw,
                            const uint8_t pin[64],
                            const struct emex64_img4_device *device,
                            size_t *im4p_start,
                            uint8_t expected[64])
{
    size_t at = 0;
    uint64_t outer, inner, payload;
    struct der ctx, im4m;
    struct der_list list;
    uint8_t hash[64];

    if(!raw || raw > UINT64_C(2147483648) || raw % 4096 ||
       !pn || pn > 65536 || !tn || tn > 65536 ||
       hdr(prefix, pn, &at, 0x30, &outer) ||
       outer != pn + raw + tn - at ||
       small(prefix, pn, &at, "IMG4"))
    {
        return -1;
    }

    *im4p_start = at;

    if(hdr(prefix, pn, &at, 0x30, &inner) ||
       inner != pn + raw - at ||
       small(prefix, pn, &at, "IM4P") ||
       small(prefix, pn, &at, "syst") ||
       small(prefix, pn, &at, NULL) ||
       hdr(prefix, pn, &at, 0x04, &payload) ||
       payload != raw || at != pn)
    {
        return -1;
    }

    if(der_read(tail, tn, &ctx) ||
       ctx.element_size != tn ||
       ctx.cls != DER_CONTEXT ||
       !ctx.constructed || ctx.tag != 0)
    {
        return -1;
    }

    der_open(&ctx, &list);

    if(der_expect(&list, DER_UNIVERSAL, 1, DER_SEQUENCE, &im4m) ||
       !der_end(&list) ||
       shake(hash, &im4m) ||
       CRYPTO_memcmp(hash, pin, 64))
    {
        return -1;
    }

    return manifest_digest(&im4m, FCC("syst"), device, expected);
}
