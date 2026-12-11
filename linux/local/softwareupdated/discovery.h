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

#ifndef SHIRA_DISCOVERY_H
#define SHIRA_DISCOVERY_H

#define SU_ARCHIVE_MAX (8ULL * 1024 * 1024 * 1024)

#ifndef SU_PRODUCT_TYPE
#define SU_PRODUCT_TYPE "EmexGeneric1,1"
#endif

#ifndef SU_DEFAULT_SERVER
#define SU_DEFAULT_SERVER "https://gs.emexlabs.org"
#endif

struct su_asset {
    char build[65];
    char hash[65];
    uint64_t size;
};

static int su_origin(const char *url,
                     int allow_http)
{
    const char *p = NULL;
    if(!strncmp(url, "https://", 8))
    {
        p = url + 8;
    }
    else if(allow_http && !strncmp(url, "http://", 7))
    {
        p = url + 7;
    }

    return p && *p && strlen(url) < 1024 &&
           strspn(p, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789.:-[]") == strlen(p);
}

static int su_net(CURL *c,
                  const char *url,
                  int allow_http)
{
#define NET(o, v) do { \
    if(curl_easy_setopt(c, o, v) != CURLE_OK) \
    { \
        return -1; \
    } \
} while(0)

    NET(CURLOPT_URL, url);
    NET(CURLOPT_SSL_VERIFYPEER, 1L);
    NET(CURLOPT_SSL_VERIFYHOST, 2L);
    NET(CURLOPT_FOLLOWLOCATION, 0L);
    NET(CURLOPT_CONNECTTIMEOUT, 15L);
    NET(CURLOPT_TIMEOUT, 1800L);
    NET(CURLOPT_NOSIGNAL, 1L);
    NET(CURLOPT_LOW_SPEED_LIMIT, 1024L);
    NET(CURLOPT_LOW_SPEED_TIME, 60L);

    const char *ca = getenv("SOFTWAREUPDATE_CA_FILE");
    if(ca && *ca)
    {
        NET(CURLOPT_CAINFO, ca);
    }

#if LIBCURL_VERSION_NUM >= 0x075500
    NET(CURLOPT_PROTOCOLS_STR, allow_http ? "http,https" : "https");
#else
    NET(CURLOPT_PROTOCOLS, (long)(allow_http ? (CURLPROTO_HTTP | CURLPROTO_HTTPS) : CURLPROTO_HTTPS));
#endif

#undef NET
    return 0;
}

static char *su_plist_string(plist_t p,
                             const char *key)
{
    char *s = NULL;
    plist_t n = plist_dict_get_item(p, key);
    if(n && plist_get_node_type(n) == PLIST_STRING)
    {
        plist_get_string_val(n, &s);
    }

    return s;
}

static int su_hexhash(const char *s)
{
    return s && strlen(s) == 64 && strspn(s, "0123456789abcdef") == 64;
}

static int su_match_product(plist_t p)
{
    plist_t a = plist_dict_get_item(p, "products");
    if(!a || plist_get_node_type(a) != PLIST_ARRAY)
    {
        return 0;
    }

    uint32_t n = plist_array_get_size(a);
    if(n > 256)
    {
        return 0;
    }

    for(uint32_t i = 0; i < n; i++)
    {
        plist_t v = plist_array_get_item(a, i);
        char *s = NULL;
        if(v && plist_get_node_type(v) == PLIST_STRING)
        {
            plist_get_string_val(v, &s);
        }

        int match = s && !strcmp(s, SU_PRODUCT_TYPE);
        free(s);
        if(match)
        {
            return 1;
        }
    }

    return 0;
}

static void su_current_build(char build[65])
{
    build[0] = 0;
    FILE *f = fopen("/usr/lib/os-release", "r");
    if(!f)
    {
        return;
    }

    char line[256];
    while(fgets(line, sizeof(line), f))
    {
        if(!strncmp(line, "BUILD_ID=", 9))
        {
            char *p = line + 9;
            p[strcspn(p, "\r\n")] = 0;
            size_t n = strlen(p);
            if(n >= 2 && p[0] == '"' && p[n - 1] == '"')
            {
                p[n - 1] = 0;
                p++;
            }

            if(valid_build(p))
            {
                memcpy(build, p, strlen(p) + 1);
            }

            break;
        }
    }

    fclose(f);
}

static int su_catalog(const char *server,
                      int allow_http,
                      const char *wanted,
                      struct su_asset *out)
{
    char url[1200], current[65];
    struct response r = {0};
    plist_t doc = NULL;
    CURL *c = NULL;
    int rc = -1;

    if(!su_origin(server, allow_http))
    {
        return error("invalid server origin (HTTPS required unless explicit development HTTP)");
    }

    snprintf(url, sizeof(url), "%s/api/v1/ota/catalog.plist", server);
    c = curl_easy_init();
    if(!c || su_net(c, url, allow_http) || curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, receive) != CURLE_OK || curl_easy_setopt(c, CURLOPT_WRITEDATA, &r) != CURLE_OK)
    {
        goto done;
    }

    CURLcode code = curl_easy_perform(c);
    long status = 0;
    curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &status);
    if(code != CURLE_OK || status != 200 || !r.len)
    {
        fprintf(stderr, "softwareupdated: catalog failed (HTTP %ld, %s)\n", status, curl_easy_strerror(code));
        goto done;
    }

    plist_from_xml(r.data, (uint32_t)r.len, &doc);
    plist_t rows = doc ? plist_dict_get_item(doc, "builds") : NULL;
    if(!rows || plist_get_node_type(rows) != PLIST_ARRAY || plist_array_get_size(rows) > 10000)
    {
        goto done;
    }

    su_current_build(current);
    if(!wanted)
    {
        printf("Available OTA releases for %s (current build: %s)\n", SU_PRODUCT_TYPE, *current ? current : "unknown");
    }

    int count = 0;
    for(uint32_t i = 0; i < plist_array_get_size(rows); i++)
    {
        plist_t row = plist_array_get_item(rows, i);
        if(!row || plist_get_node_type(row) != PLIST_DICT || !su_match_product(row))
        {
            continue;
        }

        char *b = su_plist_string(row, "build");
        char *h = su_plist_string(row, "sha256");
        char *v = su_plist_string(row, "version");
        uint64_t n = 0;

        if(valid_build(b) && su_hexhash(h) && !get_uint(row, "size", &n) && n > 0 && n <= SU_ARCHIVE_MAX)
        {
            int signed_ok = true_is(row, "signed");
            if(!wanted)
            {
                printf("  %s  %s  %.1f MiB  %s%s\n", b, v ? v : "", (double)n / 1048576.0, signed_ok ? "signed" : "unsigned", !strcmp(b, current) ? " (installed)" : "");
                count++;
            }
            else if(signed_ok && (!strcmp(wanted, "latest") || !strcmp(wanted, b)))
            {
                if(!strcmp(wanted, "latest") && !strcmp(b, current))
                {
                    error("latest signed OTA is already installed");
                    free(b);
                    free(h);
                    free(v);
                    goto done;
                }

                snprintf(out->build, sizeof(out->build), "%s", b);
                memcpy(out->hash, h, 65);
                out->size = n;
                free(b);
                free(h);
                free(v);
                rc = 0;
                goto done;
            }
        }

        free(b);
        free(h);
        free(v);
    }

    if(!wanted)
    {
        if(!count)
        {
            puts("No compatible OTA releases.");
        }

        rc = 0;
    }
    else
    {
        error("no matching signed OTA for this product");
    }

done:
    if(c)
    {
        curl_easy_cleanup(c);
    }

    free(r.data);
    plist_free(doc);
    return rc;
}

struct su_download {
    int fd;
    uint64_t size;
    uint64_t done;
    EVP_MD_CTX *ctx;
    struct su_progress progress;
};

static size_t su_download_write(char *p,
                                size_t a,
                                size_t b,
                                void *arg)
{
    struct su_download *d = arg;
    if(a && b > SIZE_MAX / a)
    {
        return 0;
    }

    size_t n = a * b;
    if(n > d->size - d->done || write_all(d->fd, p, n) || EVP_DigestUpdate(d->ctx, p, n) != 1)
    {
        return 0;
    }

    d->done += n;
    progress_update(&d->progress, d->done);
    return n;
}

static int su_finish_hash(EVP_MD_CTX *ctx,
                          const char *hash)
{
    unsigned char digest[32];
    unsigned int n = 0;
    char hex[65];

    if(EVP_DigestFinal_ex(ctx, digest, &n) != 1 || n != 32)
    {
        return -1;
    }

    for(unsigned i = 0; i < 32; i++)
    {
        snprintf(hex + i * 2, 3, "%02x", digest[i]);
    }

    return strcmp(hex, hash) ? -1 : 0;
}

static int su_verify_cached(int fd,
                            const struct su_asset *a)
{
    struct stat st;
    unsigned char buf[128 * 1024];
    uint64_t total = 0;
    int rc = -1;
    EVP_MD_CTX *ctx = EVP_MD_CTX_new();

    if(!ctx || fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_uid != geteuid() || (st.st_mode & 0077) || (uint64_t)st.st_size != a->size || EVP_DigestInit_ex(ctx, EVP_sha256(), NULL) != 1)
    {
        goto out;
    }

    for(;;)
    {
        ssize_t n = read(fd, buf, sizeof(buf));
        if(n < 0 && errno == EINTR)
        {
            continue;
        }

        if(n < 0)
        {
            goto out;
        }

        if(!n)
        {
            break;
        }

        if((uint64_t)n > a->size - total || EVP_DigestUpdate(ctx, buf, (size_t)n) != 1)
        {
            goto out;
        }

        total += (uint64_t)n;
    }

    if(total == a->size && !su_finish_hash(ctx, a->hash))
    {
        rc = 0;
    }

out:
    EVP_MD_CTX_free(ctx);
    return rc;
}

static int su_download(int root,
                       const char *stage,
                       const char *server,
                       int allow_http,
                       const struct su_asset *a,
                       char path[PATH_MAX])
{
    char name[96], url[1200];
    struct su_download d = { .fd = -1, .size = a->size };
    CURL *c = NULL;
    int rc = -1, temp = 0;

    snprintf(name, sizeof(name), "download-%s.zip", a->build);
    int n = snprintf(path, PATH_MAX, "%s/%s", stage, name);
    if(n < 0 || n >= PATH_MAX)
    {
        return -1;
    }

    d.fd = openat(root, name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if(d.fd >= 0)
    {
        rc = su_verify_cached(d.fd, a);
        close(d.fd);
        if(!rc)
        {
            printf("Verified cached OTA: %s\n", path);
        }
        else
        {
            error("existing download invalid; remove it locally before retrying");
        }

        return rc;
    }

    if(errno != ENOENT)
    {
        return -1;
    }

    if(unlinkat(root, ".download-partial", 0) && errno != ENOENT)
    {
        return -1;
    }

    d.fd = openat(root, ".download-partial", O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if(d.fd < 0)
    {
        return -1;
    }

    temp = 1;
    d.ctx = EVP_MD_CTX_new();
    c = curl_easy_init();
    snprintf(url, sizeof(url), "%s/assets/ota/%s", server, a->build);
    if(!d.ctx || !c || EVP_DigestInit_ex(d.ctx, EVP_sha256(), NULL) != 1 || su_net(c, url, allow_http) || curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, su_download_write) != CURLE_OK || curl_easy_setopt(c, CURLOPT_WRITEDATA, &d) != CURLE_OK)
    {
        goto done;
    }

    progress_start(&d.progress, "Downloading", a->build, a->size);
    CURLcode code = curl_easy_perform(c);
    long status = 0;
    curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &status);
    if(code != CURLE_OK || status != 200 || d.done != a->size || su_finish_hash(d.ctx, a->hash) || fsync(d.fd))
    {
        error("OTA download failed size or SHA256 validation");
        goto done;
    }

    if(close(d.fd))
    {
        d.fd = -1;
        goto done;
    }

    d.fd = -1;
    if(linkat(root, ".download-partial", root, name, 0) || fsync(root))
    {
        goto done;
    }

    rc = 0;
    printf("Downloaded and verified %s\n", path);

done:
    if(c)
    {
        curl_easy_cleanup(c);
    }

    EVP_MD_CTX_free(d.ctx);
    if(d.fd >= 0)
    {
        close(d.fd);
    }

    if(temp)
    {
        unlinkat(root, ".download-partial", 0);
        fsync(root);
    }

    return rc;
}

#endif /* SHIRA_DISCOVERY_H */
