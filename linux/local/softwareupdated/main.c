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

#define _GNU_SOURCE
#define _FILE_OFFSET_BITS 64

#include <curl/curl.h>
#include <openssl/evp.h>
#include <plist/plist.h>
#include <unzip.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define OTA_MODE_NORMAL     0U
#define OTA_MODE_REQUESTED  1U
#define OTA_MODE_INSTALLING 2U
#define OTA_NVRAM_BYTES     65536U

static int ota_mode_open(void)
{
    int fd = open("/dev/nvram", O_RDWR | O_CLOEXEC | O_NOFOLLOW);
    if(fd < 0)
    {
        return -1;
    }

    struct stat st;
    if(fstat(fd, &st) || !S_ISCHR(st.st_mode))
    {
        close(fd);
        errno = ENODEV;
        return -1;
    }

    if(flock(fd, LOCK_EX | LOCK_NB))
    {
        int saved = errno;
        close(fd);
        errno = saved;
        return -1;
    }

    return fd;
}

static int ota_nvram_read(int fd,
                          uint8_t *buf)
{
    size_t off = 0;
    while(off < OTA_NVRAM_BYTES)
    {
        ssize_t n = pread(fd, buf + off, OTA_NVRAM_BYTES - off, (off_t)off);
        if(n < 0 && errno == EINTR)
        {
            continue;
        }

        if(n <= 0)
        {
            if(!n)
            {
                errno = EIO;
            }

            return -1;
        }

        off += (size_t)n;
    }

    return 0;
}

static uint8_t ota_nvram_checksum(const uint8_t *h)
{
    unsigned sum = h[0];
    for(size_t i = 2; i < 16; ++i)
    {
        sum += h[i];
        sum = (sum & 0xFF) + (sum >> 8);
    }

    return (uint8_t)sum;
}

static int ota_nvram_blank(const uint8_t *buf)
{
    for(size_t i = 0; i < OTA_NVRAM_BYTES; ++i)
    {
        if(buf[i] != 0)
        {
            return 0;
        }
    }

    return 1;
}

static void ota_nvram_init_common(uint8_t *buf)
{
    const size_t blocks = OTA_NVRAM_BYTES / 16;
    buf[0] = 0x70;
    buf[2] = (uint8_t)(blocks >> 8);
    buf[3] = (uint8_t)blocks;
    memcpy(buf + 4, "common", 6);
    buf[1] = ota_nvram_checksum(buf);
}

static int ota_nvram_common(const uint8_t *buf,
                            size_t *start,
                            size_t *end)
{
    static const uint8_t common[12] = "common";
    for(size_t pos = 0; pos <= OTA_NVRAM_BYTES - 16;)
    {
        const uint8_t *h = buf + pos;
        size_t len = (((size_t)h[2] << 8) | h[3]) * 16;
        if(len < 16 || len > OTA_NVRAM_BYTES - pos ||
           ota_nvram_checksum(h) != h[1])
        {
            break;
        }

        if(h[0] == 0x70 && !memcmp(h + 4, common, sizeof(common)))
        {
            if(len < 32)
            {
                break;
            }

            *start = pos + 16;
            *end = pos + len;
            return 0;
        }

        pos += len;
    }

    errno = EINVAL;
    return -1;
}

static int ota_nvram_scan(const uint8_t *buf,
                          uint32_t *mode,
                          size_t *value,
                          size_t *slot,
                          size_t *end)
{
    static const char key[] = "ota-update";
    size_t p;

    if(ota_nvram_common(buf, &p, end))
    {
        return -1;
    }

    *mode = OTA_MODE_NORMAL;
    *value = SIZE_MAX;

    while(p < *end && buf[p])
    {
        const uint8_t *nul = memchr(buf + p, 0, *end - p);
        if(!nul)
        {
            goto invalid;
        }

        size_t n = (size_t)(nul - (buf + p));
        const uint8_t *eq = memchr(buf + p, '=', n);
        if(!eq || eq == buf + p)
        {
            goto invalid;
        }

        if((size_t)(eq - (buf + p)) == sizeof(key) - 1 &&
           !memcmp(buf + p, key, sizeof(key) - 1))
        {
            if(*value != SIZE_MAX || nul - eq != 2 || eq[1] < '0' || eq[1] > '2')
            {
                goto invalid;
            }

            *value = (size_t)(eq + 1 - buf);
            *mode = (uint32_t)(eq[1] - '0');
        }

        p += n + 1;
    }

    if(p >= *end)
    {
        goto invalid;
    }

    *slot = p;
    return 0;

invalid:
    errno = EINVAL;
    return -1;
}

static int ota_mode_get(int fd,
                        uint32_t *mode)
{
    uint8_t *buf = malloc(OTA_NVRAM_BYTES);
    if(!buf)
    {
        return -1;
    }

    size_t value, slot, end;
    int rc = ota_nvram_read(fd, buf);
    if(!rc)
    {
        if(ota_nvram_blank(buf))
        {
            *mode = OTA_MODE_NORMAL;
        }
        else
        {
            rc = ota_nvram_scan(buf, mode, &value, &slot, &end);
        }
    }

    int saved = errno;
    free(buf);
    errno = saved;
    return rc;
}

static int ota_mode_transition(int fd,
                               uint32_t from,
                               uint32_t to)
{
    if(!((from == 0 && to == 1) || (from == 1 && to == 0)))
    {
        errno = EINVAL;
        return -1;
    }

    uint8_t *buf = malloc(2U * OTA_NVRAM_BYTES);
    if(!buf)
    {
        return -1;
    }

    uint8_t *verify = buf + OTA_NVRAM_BYTES;
    uint32_t actual;
    size_t value, slot, end, pos, len;
    int rc = -1;

    if(ota_nvram_read(fd, buf))
    {
        goto done;
    }

    int blank = ota_nvram_blank(buf);
    if(blank)
    {
        if(from != OTA_MODE_NORMAL)
        {
            errno = EBUSY;
            goto done;
        }

        ota_nvram_init_common(buf);
    }

    if(ota_nvram_scan(buf, &actual, &value, &slot, &end))
    {
        goto done;
    }

    if(actual != from)
    {
        errno = EBUSY;
        goto done;
    }

    if(value != SIZE_MAX)
    {
        pos = value;
        len = 1;
        buf[pos] = (uint8_t)('0' + to);
    }
    else
    {
        static const char entry[] = "ota-update=1\0";
        pos = slot;
        len = sizeof(entry);
        if(len > end - pos)
        {
            errno = ENOSPC;
            goto done;
        }

        for(size_t i = 0; i < len; ++i)
        {
            if(buf[pos + i])
            {
                errno = EINVAL;
                goto done;
            }
        }

        memcpy(buf + pos, entry, len);
    }

    if(blank)
    {
        len += pos;
        pos = 0;
    }

    ssize_t n = pwrite(fd, buf + pos, len, (off_t)pos);
    if(n != (ssize_t)len)
    {
        if(n >= 0)
        {
            errno = EIO;
        }

        goto done;
    }

    if(ota_nvram_read(fd, verify))
    {
        goto done;
    }

    if(memcmp(buf, verify, OTA_NVRAM_BYTES))
    {
        errno = EIO;
        goto done;
    }

    rc = 0;

done:
    {
        int saved = errno;
        free(buf);
        errno = saved;
    }

    return rc;
}

struct emex64_apnonce {
    uint8_t bytes[32];
};

#define EMEX64_APNONCE_GENERATE _IOR('N', 0x00, struct emex64_apnonce)
_Static_assert(sizeof(struct emex64_apnonce) == 32, "ApNonce ABI mismatch");

#define DEFAULT_STAGE "/private/data/SoftwareUpdate"
#define MANIFEST_PATH "AssetData/BuildManifest.plist"
#define META_MAX      65536U
#define REPLY_MAX     (2U * 1024U * 1024U)
#define PAYLOAD_MAX   (3ULL * 1024 * 1024 * 1024)
#define COUNT         7
#define BOOT_COUNT    5

static const struct component {
    const char *name;
    const char *type;
    const char *path;
    const char *file;
} spec[COUNT] = {
    { "LLB",               "illb", "AssetData/boot/LLB.e642500.im4p",                       "LLB.img4" },
    { "eBoot",             "ebot", "AssetData/boot/eBoot.e642500.im4p",                     "eBoot.img4" },
    { "BootLogo",          "logo", "AssetData/boot/EmexLogo.e642500.im4p",                  "BootLogo.img4" },
    { "KernelCache",       "krnl", "AssetData/boot/kernelcache.release.e642500.im4p",       "KernelCache.img4" },
    { "System",            "syst", "AssetData/payloadv2/System.im4p",                       "System.img4" },
    { "UpdateKernelCache", "rkrn", "AssetData/UpdateBrain/kernelcache.update.e642500.im4p", "UpdateKernelCache.img4" },
    { "UpdateRamDisk",     "rdsk", "AssetData/UpdateBrain/UpdateRamDisk.e642500.im4p",      "UpdateRamDisk.img4" }
};

static const char *extra[] = {
    "BuildManifest.plist",
    "BootManifest.im4m",
    "UpdateManifest.im4m",
    "UpdateBootManifest.img4",
    "Preparation.plist",
    "TSSRequest.plist",
    "raw.im4p",
    NULL
};

static int error(const char *s)
{
    fprintf(stderr, "softwareupdated: %s\n", s);
    return -1;
}

static int str_is(plist_t p,
                  const char *k,
                  const char *v)
{
    plist_t n = plist_dict_get_item(p, k);
    char *s = NULL;
    if(!n || plist_get_node_type(n) != PLIST_STRING)
    {
        return 0;
    }

    plist_get_string_val(n, &s);
    int ok = s && !strcmp(s, v);
    free(s);
    return ok;
}

static int get_uint(plist_t p,
                    const char *k,
                    uint64_t *v)
{
    plist_t n = plist_dict_get_item(p, k);
    if(!n || plist_get_node_type(n) != PLIST_UINT)
    {
        return -1;
    }

    plist_get_uint_val(n, v);
    return 0;
}

static int uint_is(plist_t p,
                   const char *k,
                   uint64_t v)
{
    uint64_t n;
    return !get_uint(p, k, &n) && n == v;
}

static int true_is(plist_t p,
                   const char *k)
{
    plist_t n = plist_dict_get_item(p, k);
    uint8_t b = 0;
    if(n && plist_get_node_type(n) == PLIST_BOOLEAN)
    {
        plist_get_bool_val(n, &b);
    }

    return b == 1;
}

static int get_data(plist_t p,
                    const char *k,
                    char **out,
                    uint64_t *len)
{
    plist_t n = plist_dict_get_item(p, k);
    *out = NULL;
    *len = 0;
    if(!n || plist_get_node_type(n) != PLIST_DATA)
    {
        return -1;
    }

    plist_get_data_val(n, out, len);
    return *out && *len ? 0 : -1;
}

static int write_all(int fd,
                     const void *ptr,
                     size_t n)
{
    const unsigned char *p = ptr;
    while(n)
    {
        ssize_t w = write(fd, p, n);
        if(w < 0 && errno == EINTR)
        {
            continue;
        }

        if(w <= 0)
        {
            return -1;
        }

        p += w;
        n -= (size_t)w;
    }

    return 0;
}

static int save(int dir,
                const char *name,
                const void *p,
                size_t n)
{
    int fd = openat(dir, name, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if(fd < 0)
    {
        return -1;
    }

    int rc = write_all(fd, p, n);
    if(!rc && fsync(fd))
    {
        rc = -1;
    }

    if(close(fd))
    {
        rc = -1;
    }

    return rc;
}

static int save_plist(int dir,
                      const char *name,
                      plist_t p)
{
    char *xml = NULL;
    uint32_t n = 0;
    plist_to_xml(p, &xml, &n);
    int rc = xml && n ? save(dir, name, xml, n) : -1;
    free(xml);
    return rc;
}

/* Stage under an administrator-owned directory, without traversing symlinks. */
static int stage_root(const char *path)
{
    if(path[0] != '/' || !path[1] || strlen(path) >= PATH_MAX ||
       path[strlen(path) - 1] == '/' || strstr(path, "//"))
    {
        return -1;
    }

    char buf[PATH_MAX];
    strcpy(buf, path);
    int fd = open("/", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if(fd < 0)
    {
        return -1;
    }

    char *s = NULL;
    for(char *p = strtok_r(buf, "/", &s); p; p = strtok_r(NULL, "/", &s))
    {
        if(!strcmp(p, ".") || !strcmp(p, ".."))
        {
            close(fd);
            return -1;
        }

        int last = !*s;
        int next = openat(fd, p, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        if(next < 0 && errno == ENOENT && last)
        {
            if(mkdirat(fd, p, 0700) || fsync(fd))
            {
                close(fd);
                return -1;
            }

            next = openat(fd, p, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        }

        close(fd);
        if(next < 0)
        {
            return -1;
        }

        fd = next;
        struct stat st;
        if(fstat(fd, &st) || (last && (st.st_uid != geteuid() || (st.st_mode & 0077))) ||
           (!last && ((st.st_uid != 0 && st.st_uid != geteuid()) || ((st.st_mode & 0022) && !(st.st_mode & S_ISVTX)))))
        {
            close(fd);
            return -1;
        }
    }

    if(!strcmp(path, "/"))
    {
        close(fd);
        return -1;
    }

    return fd;
}

static int lock_root(int root)
{
    int fd = openat(root, ".lock", O_RDWR | O_CREAT | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK, 0600);
    struct stat st;
    if(fd < 0)
    {
        return -1;
    }

    if(fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_uid != geteuid() || (st.st_mode & 0077) || flock(fd, LOCK_EX | LOCK_NB))
    {
        close(fd);
        return -1;
    }

    return fd;
}

static int clean(int root,
                 const char *name)
{
    int fd = openat(root, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if(fd < 0)
    {
        return errno == ENOENT ? 0 : -1;
    }

    struct stat st;
    int rc = 0;
    if(fstat(fd, &st) || st.st_uid != geteuid() || (st.st_mode & 0077))
    {
        close(fd);
        return -1;
    }

    for(int i = 0; i < COUNT; i++)
    {
        if(unlinkat(fd, spec[i].file, 0) && errno != ENOENT)
        {
            rc = -1;
        }
    }

    for(int i = 0; extra[i]; i++)
    {
        if(unlinkat(fd, extra[i], 0) && errno != ENOENT)
        {
            rc = -1;
        }
    }

    close(fd);
    if(rc || unlinkat(root, name, AT_REMOVEDIR) || fsync(root))
    {
        return -1;
    }

    return 0;
}

static int zip_size(unzFile z,
                    const char *name,
                    uint64_t *size,
                    uint64_t max)
{
    unz_global_info64 global;
    unz64_file_pos found;
    unsigned int matches = 0;

    if(unzGetGlobalInfo64(z, &global) != UNZ_OK ||
       !global.number_entry || global.number_entry > 4096 ||
       unzGoToFirstFile(z) != UNZ_OK)
    {
        return -1;
    }

    for(ZPOS64_T i = 0; i < global.number_entry; i++)
    {
        unz_file_info64 info;
        char path[PATH_MAX];
        if(unzGetCurrentFileInfo64(z, &info, NULL, 0, NULL, 0, NULL, 0) != UNZ_OK ||
           !info.size_filename || info.size_filename >= sizeof(path) ||
           unzGetCurrentFileInfo64(z, &info, path, sizeof(path), NULL, 0, NULL, 0) != UNZ_OK ||
           memchr(path, 0, info.size_filename))
        {
            return -1;
        }

        path[info.size_filename] = 0;
        if(!strcmp(path, name))
        {
            if(++matches != 1 || !info.uncompressed_size || info.uncompressed_size > max ||
               (info.flag & 1) || (info.compression_method != 0 && info.compression_method != Z_DEFLATED) ||
               unzGetFilePos64(z, &found) != UNZ_OK)
            {
                return -1;
            }

            *size = info.uncompressed_size;
        }

        int rc = unzGoToNextFile(z);
        if(rc != (i + 1 == global.number_entry ? UNZ_END_OF_LIST_OF_FILE : UNZ_OK))
        {
            return -1;
        }
    }

    return matches == 1 && unzGoToFilePos64(z, &found) == UNZ_OK ? 0 : -1;
}

static unsigned char *read_meta(unzFile z,
                                uint64_t *size)
{
    if(zip_size(z, MANIFEST_PATH, size, META_MAX) || unzOpenCurrentFile(z) != UNZ_OK)
    {
        return NULL;
    }

    unsigned char *p = malloc((size_t)*size);
    size_t off = 0;
    int ok = p != NULL;

    while(ok && off < *size)
    {
        int n = unzReadCurrentFile(z, p + off, (unsigned int)(*size - off));
        if(n <= 0)
        {
            ok = 0;
        }
        else
        {
            off += (size_t)n;
        }
    }

    unsigned char c;
    if(ok && unzReadCurrentFile(z, &c, 1) != 0)
    {
        ok = 0;
    }

    if(unzCloseCurrentFile(z) != UNZ_OK)
    {
        ok = 0;
    }

    if(!ok)
    {
        free(p);
        return NULL;
    }

    return p;
}

static int ota_der_element(FILE *f,
                           int tag,
                           off_t limit,
                           off_t *end)
{
    off_t pos = ftello(f);
    if(pos < 0 || pos > limit || limit - pos < 2 || fgetc(f) != tag)
    {
        return -1;
    }

    int first = fgetc(f);
    if(first == EOF)
    {
        return -1;
    }

    uint64_t len = (unsigned int)first;
    if(first & 0x80)
    {
        unsigned int n = (unsigned int)first & 0x7f;
        if(!n || n > 8 || (uint64_t)(limit - pos - 2) < n)
        {
            return -1;
        }

        len = 0;
        for(unsigned int i = 0; i < n; i++)
        {
            int byte = fgetc(f);
            if(byte == EOF || (!i && !byte))
            {
                return -1;
            }

            len = (len << 8) | (unsigned int)byte;
        }

        if(len < 128)
        {
            return -1;
        }
    }

    pos = ftello(f);
    if(pos < 0 || pos > limit || len > (uint64_t)(limit - pos))
    {
        return -1;
    }

    *end = pos + (off_t)len;
    return 0;
}

static int ota_check_im4p(FILE *f,
                          off_t size,
                          const char *type)
{
    off_t outer, end, pos;
    char value[4];

    if(strlen(type) != 4 || fseeko(f, 0, SEEK_SET) ||
       ota_der_element(f, 0x30, size, &outer) || outer != size ||
       ota_der_element(f, 0x16, outer, &end) ||
       (pos = ftello(f)) < 0 || end - pos != 4 ||
       fread(value, 1, 4, f) != 4 || memcmp(value, "IM4P", 4) ||
       ota_der_element(f, 0x16, outer, &end) ||
       (pos = ftello(f)) < 0 || end - pos != 4 ||
       fread(value, 1, 4, f) != 4 || memcmp(value, type, 4) ||
       ota_der_element(f, 0x16, outer, &end) || fseeko(f, end, SEEK_SET) ||
       ota_der_element(f, 0x04, outer, &end) ||
       (pos = ftello(f)) < 0 || end <= pos || fseeko(f, end, SEEK_SET))
    {
        return -1;
    }

    if(end != outer && (ota_der_element(f, 0x04, outer, &end) || end != outer))
    {
        return -1;
    }

    return fseeko(f, 0, SEEK_SET) ? -1 : 0;
}

#define SU_SHAKE_RATE 136U

struct su_shake256 {
    uint64_t state[25];
    size_t used;
};

#if defined(__emex64__)
#define SU_SHAKE_BACKEND "emex64 keccakf1600"

static inline void su_keccakf1600(uint64_t a[25])
{
    __asm__ __volatile__("keccakf1600 %0" : : "r"(a) : "memory");
}
#else
#define SU_SHAKE_BACKEND "portable host-test Keccak"

static inline uint64_t su_rol(uint64_t v,
                              unsigned int n)
{
    return (v << n) | (v >> ((64U - n) & 63U));
}

static void su_keccakf1600(uint64_t a[25])
{
    static const uint64_t rc[24] = {
        0x0000000000000001ULL, 0x0000000000008082ULL,
        0x800000000000808aULL, 0x8000000080008000ULL,
        0x000000000000808bULL, 0x0000000080000001ULL,
        0x8000000080008081ULL, 0x8000000000008009ULL,
        0x000000000000008aULL, 0x0000000000000088ULL,
        0x0000000080008009ULL, 0x000000008000000aULL,
        0x000000008000808bULL, 0x800000000000008bULL,
        0x8000000000008089ULL, 0x8000000000008003ULL,
        0x8000000000008002ULL, 0x8000000000000080ULL,
        0x000000000000800aULL, 0x800000008000000aULL,
        0x8000000080008081ULL, 0x8000000000008080ULL,
        0x0000000080000001ULL, 0x8000000080008008ULL
    };
    static const unsigned int rot[25] = {
        0, 1, 62, 28, 27, 36, 44, 6, 55, 20, 3, 10, 43, 25, 39,
        41, 45, 15, 21, 8, 18, 2, 61, 56, 14
    };

    for(unsigned int r = 0; r < 24; r++)
    {
        uint64_t b[25], c[5], d[5];
        for(unsigned int x = 0; x < 5; x++)
        {
            c[x] = a[x] ^ a[x + 5] ^ a[x + 10] ^ a[x + 15] ^ a[x + 20];
        }

        for(unsigned int x = 0; x < 5; x++)
        {
            d[x] = c[(x + 4) % 5] ^ su_rol(c[(x + 1) % 5], 1);
        }

        for(unsigned int y = 0; y < 5; y++)
        {
            for(unsigned int x = 0; x < 5; x++)
            {
                b[y + 5 * ((2 * x + 3 * y) % 5)] = su_rol(a[x + 5 * y] ^ d[x], rot[x + 5 * y]);
            }
        }

        for(unsigned int y = 0; y < 5; y++)
        {
            for(unsigned int x = 0; x < 5; x++)
            {
                a[x + 5 * y] = b[x + 5 * y] ^ (~b[(x + 1) % 5 + 5 * y] & b[(x + 2) % 5 + 5 * y]);
            }
        }

        a[0] ^= rc[r];
    }
}
#endif

static inline uint64_t su_load64(const unsigned char *p)
{
    uint64_t v;
    memcpy(&v, p, sizeof(v));
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
    v = __builtin_bswap64(v);
#endif
    return v;
}

static void su_shake_init(struct su_shake256 *s)
{
    memset(s, 0, sizeof(*s));
}

static inline void su_shake_absorb_block(struct su_shake256 *s,
                                         const unsigned char *p)
{
    for(unsigned int i = 0; i < 17; i++)
    {
        s->state[i] ^= su_load64(p + 8 * i);
    }

    su_keccakf1600(s->state);
}

static inline void su_shake_xor_byte(struct su_shake256 *s,
                                     size_t pos,
                                     unsigned char b)
{
    s->state[pos / 8] ^= (uint64_t)b << (8 * (pos % 8));
}

static void su_shake_update(struct su_shake256 *s,
                            const void *ptr,
                            size_t len)
{
    const unsigned char *p = ptr;
    if(s->used)
    {
        while(len && s->used < SU_SHAKE_RATE)
        {
            su_shake_xor_byte(s, s->used++, *p++);
            len--;
        }

        if(s->used == SU_SHAKE_RATE)
        {
            su_keccakf1600(s->state);
            s->used = 0;
        }
    }

    while(len >= SU_SHAKE_RATE)
    {
        su_shake_absorb_block(s, p);
        p += SU_SHAKE_RATE;
        len -= SU_SHAKE_RATE;
    }

    while(len)
    {
        su_shake_xor_byte(s, s->used++, *p++);
        len--;
    }
}

static void su_shake_final(struct su_shake256 *s,
                           unsigned char *out,
                           size_t len)
{
    su_shake_xor_byte(s, s->used, 0x1f);
    su_shake_xor_byte(s, SU_SHAKE_RATE - 1, 0x80);
    su_keccakf1600(s->state);
    while(len)
    {
        size_t n = len < SU_SHAKE_RATE ? len : SU_SHAKE_RATE;
        for(size_t i = 0; i < n; i++)
        {
            out[i] = (unsigned char)(s->state[i / 8] >> (8 * (i % 8)));
        }

        out += n;
        len -= n;
        if(len)
        {
            su_keccakf1600(s->state);
        }
    }

    /* The state contains only public payload bytes, not signing secrets. */
    memset(s, 0, sizeof(*s));
}

static int su_shake_selftest(void)
{
    static const unsigned char expected[160] = {
        0x01, 0xd9, 0x09, 0x52, 0xc6, 0x42, 0xa5, 0xeb, 0x2a, 0x8f, 0xc9, 0xd7, 0x13, 0xf8, 0x43, 0xa4,
        0x5d, 0x7a, 0xc0, 0x51, 0x32, 0xdd, 0xdc, 0xb2, 0xef, 0xc9, 0xbe, 0xbc, 0x27, 0xe3, 0x7b, 0xcb,
        0xe4, 0x21, 0x30, 0xc3, 0x6f, 0x35, 0x40, 0x25, 0x0a, 0xb1, 0x17, 0x96, 0x98, 0x0e, 0x77, 0x36,
        0x83, 0xf2, 0x8d, 0x07, 0xf0, 0xf8, 0x38, 0x60, 0x6f, 0xb9, 0xc4, 0x5e, 0x45, 0x2b, 0xd3, 0x8f,
        0xb9, 0xed, 0x42, 0xc8, 0x99, 0x4c, 0xba, 0xd9, 0x98, 0xa1, 0x97, 0x1c, 0xf3, 0xd7, 0xbc, 0x76,
        0x3f, 0x40, 0xcb, 0x04, 0xfe, 0xfe, 0x87, 0x6a, 0x20, 0xc2, 0x7e, 0xce, 0x85, 0x1d, 0x48, 0x95,
        0x39, 0xe1, 0xea, 0xa5, 0xec, 0xd6, 0x2b, 0xb2, 0x0b, 0xda, 0xd6, 0x52, 0x68, 0x19, 0x46, 0x2c,
        0x6e, 0x4e, 0xfb, 0x71, 0xa4, 0x5c, 0x5b, 0x46, 0xdd, 0x01, 0x26, 0x47, 0xab, 0xd1, 0xd8, 0x99,
        0xa0, 0x3d, 0x1b, 0x51, 0x4f, 0xb9, 0x38, 0x28, 0xa2, 0x1b, 0xc9, 0x36, 0x8b, 0xc2, 0x4f, 0xe6,
        0x38, 0x08, 0xd6, 0xbe, 0x56, 0x72, 0x48, 0xba, 0xe6, 0x1f, 0x38, 0xba, 0x3f, 0x9e, 0x67, 0x6b
    };
    unsigned char input[137], out[sizeof(expected)];
    struct su_shake256 s;

    for(size_t i = 0; i < sizeof(input); i++)
    {
        input[i] = (unsigned char)i;
    }

    su_shake_init(&s);
    su_shake_update(&s, input, 17);
    su_shake_update(&s, input + 17, 119);
    su_shake_update(&s, input + 136, 1);
    su_shake_final(&s, out, sizeof(out));
    return memcmp(out, expected, sizeof(out)) ? -1 : 0;
}

struct su_progress {
    const char *phase;
    const char *name;
    uint64_t size;
    uint64_t last_bytes;
    time_t last;
};

static void progress_start(struct su_progress *p,
                           const char *phase,
                           const char *name,
                           uint64_t size)
{
    *p = (struct su_progress){ phase, name, size, 0, time(NULL) };
    printf("%s %s (%.1f MiB)\n", phase, name, (double)size / 1048576.0);
    fflush(stdout);
}

static void progress_update(struct su_progress *p,
                            uint64_t done)
{
    if(done >= p->size || done - p->last_bytes < 1048576)
    {
        return;
    }

    time_t now = time(NULL);
    if(now == p->last && done - p->last_bytes < 16ULL * 1048576)
    {
        return;
    }

    printf("  %s %s: %" PRIu64 "%% (%.1f / %.1f MiB)\n",
           p->phase, p->name, done * 100 / p->size, (double)done / 1048576.0, (double)p->size / 1048576.0);
    fflush(stdout);
    p->last = now;
    p->last_bytes = done;
}

static int extract(unzFile z,
                   const struct component *c,
                   plist_t entry,
                   int dir,
                   FILE **out,
                   uint64_t *size,
                   unsigned char digest[64])
{
    uint64_t declared = 0, actual = 0, hash_len = 0;
    char *hash = NULL;
    int idx = (int)(c - spec), rc = -1;
    FILE *f = NULL;
    int entry_open = 0;
    EVP_MD_CTX *sha = NULL;
    struct su_shake256 shake;
    struct su_progress progress;
    unsigned char b[65536], transport[32];
    unsigned int nsha = 0;
    *out = NULL;

    if(!entry || plist_get_node_type(entry) != PLIST_DICT || !str_is(entry, "Path", c->path) || !str_is(entry, "Type", c->type) ||
       !str_is(entry, "ManifestGroup", idx < BOOT_COUNT ? "Boot" : "Update") || get_uint(entry, "Size", &declared) ||
       get_data(entry, "SHA256", &hash, &hash_len) || hash_len != 32 || zip_size(z, c->path, &actual, PAYLOAD_MAX) || declared != actual)
    {
        goto done;
    }

    int fd = openat(dir, "raw.im4p", O_RDWR | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if(fd < 0)
    {
        goto done;
    }

    f = fdopen(fd, "w+b");
    if(!f)
    {
        close(fd);
        goto done;
    }

    if(unzOpenCurrentFile(z) != UNZ_OK)
    {
        goto done;
    }

    entry_open = 1;
    sha = EVP_MD_CTX_new();
    if(!sha || EVP_DigestInit_ex(sha, EVP_sha256(), NULL) != 1)
    {
        goto done;
    }

    su_shake_init(&shake);
    progress_start(&progress, "Measuring", c->name, actual);
    uint64_t total = 0;

    while(total < actual)
    {
        size_t want = actual - total > sizeof(b) ? sizeof(b) : (size_t)(actual - total);
        int n = unzReadCurrentFile(z, b, (unsigned int)want);
        if(n <= 0 || (uint64_t)n > want || fwrite(b, 1, (size_t)n, f) != (size_t)n || EVP_DigestUpdate(sha, b, (size_t)n) != 1)
        {
            goto done;
        }

        su_shake_update(&shake, b, (size_t)n);
        total += (uint64_t)n;
        progress_update(&progress, total);
    }

    if(unzReadCurrentFile(z, b, 1) != 0)
    {
        goto done;
    }

    int zrc = unzCloseCurrentFile(z);
    entry_open = 0;
    if(zrc != UNZ_OK)
    {
        goto done;
    }

    su_shake_final(&shake, digest, 64);
    if(EVP_DigestFinal_ex(sha, transport, &nsha) != 1 || nsha != 32 || memcmp(transport, hash, 32) ||
       fflush(f) || ota_check_im4p(f, (off_t)actual, c->type))
    {
        goto done;
    }

    *out = f;
    f = NULL;
    *size = actual;
    rc = 0;

done:
    if(entry_open)
    {
        unzCloseCurrentFile(z);
    }

    if(f)
    {
        fclose(f);
    }

    free(hash);
    EVP_MD_CTX_free(sha);
    return rc;
}

static size_t header(unsigned char out[10],
                     unsigned char tag,
                     uint64_t n)
{
    out[0] = tag;
    if(n < 128)
    {
        out[1] = (unsigned char)n;
        return 2;
    }

    unsigned char b[8];
    size_t k = 0;
    while(n)
    {
        b[k++] = (unsigned char)n;
        n >>= 8;
    }

    out[1] = (unsigned char)(0x80 | k);
    for(size_t i = 0; i < k; i++)
    {
        out[2 + i] = b[k - i - 1];
    }

    return k + 2;
}

static int stitch(int dir,
                  const char *name,
                  FILE *payload,
                  uint64_t size,
                  const void *ticket,
                  size_t ticket_size)
{
    static const unsigned char magic[] = { 0x16, 4, 'I', 'M', 'G', '4' };
    unsigned char h[10], ctx[10], buf[65536];
    size_t cn = header(ctx, 0xa0, ticket_size);
    size_t hn = header(h, 0x30, sizeof(magic) + size + cn + ticket_size);
    int fd = openat(dir, name, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if(fd < 0)
    {
        return -1;
    }

    int rc = -1;
    if(fseeko(payload, 0, SEEK_SET) || write_all(fd, h, hn) || write_all(fd, magic, sizeof(magic)))
    {
        goto done;
    }

    uint64_t total = size;
    struct su_progress progress;
    progress_start(&progress, "Stitching", name, total);

    while(size)
    {
        size_t n = size > sizeof(buf) ? sizeof(buf) : (size_t)size;
        if(fread(buf, 1, n, payload) != n || write_all(fd, buf, n))
        {
            goto done;
        }

        size -= n;
        progress_update(&progress, total - size);
    }

    if(write_all(fd, ctx, cn) || write_all(fd, ticket, ticket_size) || fsync(fd))
    {
        goto done;
    }

    rc = 0;

done:
    if(close(fd))
    {
        rc = -1;
    }

    return rc;
}

static int ticket_shape(const void *p,
                        size_t n)
{
    FILE *f = fmemopen((void *)p, n, "rb");
    if(!f)
    {
        return -1;
    }

    off_t outer, end, pos;
    char magic[4];
    int bad = ota_der_element(f, 0x30, (off_t)n, &outer) || outer != (off_t)n || ota_der_element(f, 0x16, outer, &end) ||
              (pos = ftello(f)) < 0 || end - pos != 4 || fread(magic, 1, 4, f) != 4 || memcmp(magic, "IM4M", 4);
    fclose(f);
    return bad ? -1 : 0;
}

static int binding_ok(const void *binding,
                      size_t len,
                      const void *boot,
                      size_t boot_len)
{
    unsigned char hash[64], actual[64];
    struct su_shake256 s;
    su_shake_init(&s);
    su_shake_update(&s, boot, boot_len);
    su_shake_final(&s, hash, sizeof(hash));

    FILE *f = fmemopen((void *)binding, len, "rb");
    if(!f)
    {
        return -1;
    }

    off_t outer, end, pos;
    int bad = ota_check_im4p(f, (off_t)len, "bman") || ota_der_element(f, 0x30, (off_t)len, &outer);
    for(int i = 0; !bad && i < 3; i++)
    {
        bad = ota_der_element(f, 0x16, outer, &end) || fseeko(f, end, SEEK_SET);
    }

    if(!bad)
    {
        bad = ota_der_element(f, 0x04, outer, &end) || (pos = ftello(f)) < 0 || end - pos != 64 || end != outer || fread(actual, 1, 64, f) != 64 || memcmp(hash, actual, 64);
    }

    fclose(f);
    return bad ? -1 : 0;
}

struct response {
    char *data;
    size_t len;
};

static size_t receive(char *p,
                      size_t size,
                      size_t nmemb,
                      void *arg)
{
    struct response *r = arg;
    if(size && nmemb > SIZE_MAX / size)
    {
        return 0;
    }

    size_t n = size * nmemb;
    if(n > REPLY_MAX - r->len)
    {
        return 0;
    }

    char *next = realloc(r->data, r->len + n + 1);
    if(!next)
    {
        return 0;
    }

    r->data = next;
    memcpy(next + r->len, p, n);
    r->len += n;
    next[r->len] = 0;
    return n;
}

static plist_t personalize(const char *url,
                           plist_t req,
                           int allow_http)
{
    if(strncmp(url, "https://", 8) && !(allow_http && !strncmp(url, "http://", 7)))
    {
        error("TSS requires HTTPS (HTTP only with --allow-http for development)");
        return NULL;
    }

    char *xml = NULL;
    uint32_t len = 0;
    struct response r = {0};
    plist_t reply = NULL;
    CURL *c = curl_easy_init();
    struct curl_slist *headers = curl_slist_append(NULL, "Content-Type: application/xml");
    plist_to_xml(req, &xml, &len);
    if(!c || !headers || !xml || !len || len > META_MAX)
    {
        goto done;
    }

#define SETOPT(opt, val) do { \
    if(curl_easy_setopt(c, opt, val) != CURLE_OK) \
    { \
        goto done; \
    } \
} while(0)

    SETOPT(CURLOPT_URL, url);
    SETOPT(CURLOPT_HTTPHEADER, headers);
    SETOPT(CURLOPT_POST, 1L);
    SETOPT(CURLOPT_POSTFIELDS, xml);
    SETOPT(CURLOPT_POSTFIELDSIZE, (long)len);
    SETOPT(CURLOPT_WRITEFUNCTION, receive);
    SETOPT(CURLOPT_WRITEDATA, &r);
    SETOPT(CURLOPT_CONNECTTIMEOUT, 15L);
    SETOPT(CURLOPT_TIMEOUT, 120L);
    SETOPT(CURLOPT_NOSIGNAL, 1L);
    SETOPT(CURLOPT_FOLLOWLOCATION, 0L);
    SETOPT(CURLOPT_SSL_VERIFYPEER, 1L);
    SETOPT(CURLOPT_SSL_VERIFYHOST, 2L);
    const char *ca = getenv("SOFTWAREUPDATE_CA_FILE");
    if(ca && *ca)
    {
        SETOPT(CURLOPT_CAINFO, ca);
    }

#if LIBCURL_VERSION_NUM >= 0x075500
    SETOPT(CURLOPT_PROTOCOLS_STR, allow_http ? "http,https" : "https");
#else
    SETOPT(CURLOPT_PROTOCOLS, allow_http ? (CURLPROTO_HTTP | CURLPROTO_HTTPS) : CURLPROTO_HTTPS);
#endif
#undef SETOPT

    CURLcode code = curl_easy_perform(c);
    long status = 0;
    curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &status);
    if(code != CURLE_OK || status != 200 || !r.len)
    {
        fprintf(stderr, "softwareupdated: TSS failed (HTTP %ld, %s)\n", status, curl_easy_strerror(code));
        goto done;
    }

    plist_from_xml(r.data, (uint32_t)r.len, &reply);
    if(!reply || plist_get_node_type(reply) != PLIST_DICT || !uint_is(reply, "Status", 0) || !str_is(reply, "PackageType", "OTA"))
    {
        plist_free(reply);
        reply = NULL;
    }

done:
    if(c)
    {
        curl_easy_cleanup(c);
    }

    curl_slist_free_all(headers);
    free(xml);
    free(r.data);
    return reply;
}

static int valid_build(const char *p)
{
    return p && *p && *p != '.' && strlen(p) <= 64 &&
           strspn(p, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-") == strlen(p);
}

#include "discovery.h"

static int open_device(const char *path)
{
    int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if(fd < 0)
    {
        perror(path);
        return -1;
    }

    struct stat st;
    if(fstat(fd, &st) < 0)
    {
        perror(path);
        close(fd);
        return -1;
    }

    if(!S_ISCHR(st.st_mode))
    {
        fprintf(stderr, "softwareupdated: %s is not a character device\n", path);
        close(fd);
        return -1;
    }

    return fd;
}

static int read_exact(int fd,
                      void *out,
                      size_t size)
{
    unsigned char *p = out;
    while(size)
    {
        ssize_t n = read(fd, p, size);
        if(n < 0 && errno == EINTR)
        {
            continue;
        }

        if(n <= 0)
        {
            if(n == 0)
            {
                errno = EIO;
            }

            return -1;
        }

        p += n;
        size -= (size_t)n;
    }

    return 0;
}

static uint64_t decode_ecid(const unsigned char bytes[8])
{
    uint64_t value = 0;
    for(int i = 0; i < 8; i++)
    {
        value |= (uint64_t)bytes[i] << (8 * i);
    }

    return value;
}

static int nonzero_nonce(const unsigned char nonce[32])
{
    unsigned char any = 0;
    for(int i = 0; i < 32; i++)
    {
        any |= nonce[i];
    }

    return any != 0;
}

static int get_device_personalization(uint64_t *ecid,
                                      unsigned char nonce[32])
{
    unsigned char ecid_bytes[8];
    struct emex64_apnonce pending = {0};
    int fd = open_device("/dev/ecid");
    if(fd < 0)
    {
        return -1;
    }

    int ret = read_exact(fd, ecid_bytes, sizeof(ecid_bytes));
    if(ret < 0)
    {
        perror("read /dev/ecid");
    }

    close(fd);
    if(ret < 0)
    {
        return -1;
    }

    uint64_t id = decode_ecid(ecid_bytes);
    if(!id)
    {
        return error("device returned an invalid ECID");
    }

    fd = open_device("/dev/apnonce");
    if(fd < 0)
    {
        return -1;
    }

    /* The kernel derives and returns the pending ApNonce in one ioctl.
- Do not read /dev/apngen or derive the nonce in userspace. */
    ret = ioctl(fd, EMEX64_APNONCE_GENERATE, &pending);
    if(ret < 0)
    {
        perror("EMEX64_APNONCE_GENERATE");
    }

    close(fd);
    if(ret != 0)
    {
        return -1;
    }

    if(!nonzero_nonce(pending.bytes))
    {
        return error("device returned an invalid ApNonce");
    }

    *ecid = id;
    memcpy(nonce, pending.bytes, sizeof(pending.bytes));
    return 0;
}

static int prepare(int root,
                   const char *archive,
                   const char *url,
                   uint64_t ecid,
                   unsigned char nonce[32],
                   int allow_http,
                   const char *expected_build)
{
    struct stat st;
    if(!fstatat(root, "prepared", &st, AT_SYMLINK_NOFOLLOW) || errno != ENOENT)
    {
        return error("prepared update exists; cancel first");
    }

    if(clean(root, ".preparing"))
    {
        return error("cannot remove previous incomplete preparation");
    }

    if(mkdirat(root, ".preparing", 0700))
    {
        return error("cannot create work directory");
    }

    int dir = openat(root, ".preparing", O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    int rc = -1;
    unzFile z = NULL;
    unsigned char *meta = NULL;
    uint64_t meta_len = 0;
    plist_t m = NULL, req = NULL, res = NULL, prep = NULL;
    char *build = NULL, *boot = NULL, *update = NULL, *binding = NULL;
    uint64_t boot_len = 0, update_len = 0, binding_len = 0;
    unsigned char digests[COUNT][64];
    FILE *payloads[COUNT] = {0};
    uint64_t sizes[COUNT] = {0};

    if(dir < 0)
    {
        goto done;
    }

    printf("SHAKE256: %s\n", SU_SHAKE_BACKEND);
    fflush(stdout);
    if(su_shake_selftest())
    {
        error("SHAKE256 backend failed self-test");
        goto done;
    }

    z = unzOpen64(archive);
    if(!z)
    {
        error("cannot open OTA ZIP");
        goto done;
    }

    if(!(meta = read_meta(z, &meta_len)))
    {
        error("invalid or duplicate BuildManifest");
        goto done;
    }

    plist_from_xml((const char *)meta, (uint32_t)meta_len, &m);
    if(!m || plist_get_node_type(m) != PLIST_DICT || !str_is(m, "PackageType", "OTA") || !uint_is(m, "PackageVersion", 1) || !uint_is(m, "ManifestVersion", 2) ||
       !str_is(m, "PathBase", "ArchiveRoot") || !str_is(m, "UpdateType", "Full") || !str_is(m, "OperatingSystem", "linux") || !true_is(m, "PreserveData") ||
       !true_is(m, "RequiresPersonalization") || !true_is(m, "SystemImageIncluded") || !true_is(m, "UpdateEnvironmentIncluded"))
    {
        error("unsupported OTA manifest");
        goto done;
    }

    plist_t bn = plist_dict_get_item(m, "ProductBuildVersion");
    if(bn && plist_get_node_type(bn) == PLIST_STRING)
    {
        plist_get_string_val(bn, &build);
    }

    plist_t entries = plist_dict_get_item(m, "Manifest");
    if(!valid_build(build) || (expected_build && strcmp(expected_build, build)) || !entries || plist_get_node_type(entries) != PLIST_DICT || plist_dict_get_size(entries) != COUNT)
    {
        error("invalid build or component count");
        goto done;
    }

    req = plist_new_dict();
    plist_t measured = plist_new_dict();
    plist_dict_set_item(req, "PackageType", plist_new_string("OTA"));
    plist_dict_set_item(req, "BuildVersion", plist_new_string(build));
    plist_dict_set_item(req, "Manifest", measured);

    for(int i = 0; i < COUNT; i++)
    {
        if(extract(z, &spec[i], plist_dict_get_item(entries, spec[i].name), dir, &payloads[i], &sizes[i], digests[i]))
        {
            fprintf(stderr, "softwareupdated: invalid %s\n", spec[i].name);
            goto done;
        }

        if(unlinkat(dir, "raw.im4p", 0))
        {
            goto done;
        }

        plist_dict_set_item(measured, spec[i].name, plist_new_data((const char *)digests[i], 64));
        printf("Measured %s (%" PRIu64 " bytes)\n", spec[i].name, sizes[i]);
        fflush(stdout);
    }

    unzClose(z);
    z = NULL;

    if(!ecid && get_device_personalization(&ecid, nonce))
    {
        goto done;
    }

    plist_dict_set_item(req, "ApECID", plist_new_uint(ecid));
    plist_dict_set_item(req, "ApNonce", plist_new_data((const char *)nonce, 32));
    if(save(dir, "BuildManifest.plist", meta, (size_t)meta_len) || save_plist(dir, "TSSRequest.plist", req))
    {
        goto done;
    }

    printf("Requesting TSS personalization for %s\n", build);
    fflush(stdout);
    res = personalize(url, req, allow_http);
    if(!res || get_data(res, "BootManifest", &boot, &boot_len) || get_data(res, "ApImg4Ticket", &update, &update_len) || get_data(res, "UpdateBootManifest", &binding, &binding_len) ||
       boot_len > REPLY_MAX || update_len > REPLY_MAX || binding_len > REPLY_MAX || ticket_shape(boot, (size_t)boot_len) || ticket_shape(update, (size_t)update_len) ||
       binding_ok(binding, (size_t)binding_len, boot, (size_t)boot_len))
    {
        error("invalid TSS ticket structure or bman binding");
        goto done;
    }

    if(save(dir, "BootManifest.im4m", boot, (size_t)boot_len) || save(dir, "UpdateManifest.im4m", update, (size_t)update_len))
    {
        goto done;
    }

    FILE *bf = fmemopen(binding, (size_t)binding_len, "rb");
    if(!bf)
    {
        goto done;
    }

    int br = stitch(dir, "UpdateBootManifest.img4", bf, binding_len, update, (size_t)update_len);
    fclose(bf);
    if(br)
    {
        goto done;
    }

    for(int i = 0; i < COUNT; i++)
    {
        int sr = stitch(dir, spec[i].file, payloads[i], sizes[i], i < BOOT_COUNT ? boot : update, (size_t)(i < BOOT_COUNT ? boot_len : update_len));
        if(fclose(payloads[i]))
        {
            sr = -1;
        }

        payloads[i] = NULL;
        if(sr)
        {
            goto done;
        }

        printf("Staged %s\n", spec[i].file);
        fflush(stdout);
    }

    prep = plist_new_dict();
    plist_dict_set_item(prep, "State", plist_new_string("PreparedUnverified"));
    plist_dict_set_item(prep, "BuildVersion", plist_new_string(build));
    plist_dict_set_item(prep, "ApECID", plist_new_uint(ecid));
    plist_dict_set_item(prep, "ApNonce", plist_new_data((const char *)nonce, 32));
    plist_dict_set_item(prep, "RequiresBootVerification", plist_new_bool(1));
    if(save_plist(dir, "Preparation.plist", prep) || fsync(dir) || renameat(root, ".preparing", root, "prepared"))
    {
        goto done;
    }

    if(fsync(root))
    {
        error("publication durability uncertain; do not install");
        goto done;
    }

    rc = 0;
    printf("Prepared build %s. Tickets require trusted verification; no reboot requested.\n", build);

done:
    for(int i = 0; i < COUNT; i++)
    {
        if(payloads[i])
        {
            fclose(payloads[i]);
        }
    }

    if(z)
    {
        unzClose(z);
    }

    if(dir >= 0)
    {
        close(dir);
    }

    free(meta);
    free(build);
    free(boot);
    free(update);
    free(binding);
    plist_free(m);
    plist_free(req);
    plist_free(res);
    plist_free(prep);
    if(rc)
    {
        if(clean(root, ".preparing"))
        {
            error("incomplete stage cleanup failed");
        }

        error("preparation failed");
    }

    return rc;
}

static int parse_nonce(const char *s,
                       unsigned char out[32])
{
    if(!s || strlen(s) != 64)
    {
        return -1;
    }

    unsigned nz = 0;
    for(int i = 0; i < 32; i++)
    {
        unsigned v = 0;
        for(int j = 0; j < 2; j++)
        {
            unsigned char c = s[2 * i + j];
            unsigned x = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : 99;
            if(x > 15)
            {
                return -1;
            }

            v = v * 16 + x;
        }

        out[i] = (unsigned char)v;
        nz |= v;
    }

    return nz ? 0 : -1;
}

static int activation_file(int dir,
                           const char *name,
                           uint64_t max)
{
    int fd = openat(dir, name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if(fd < 0)
    {
        return -1;
    }

    struct stat st;
    if(fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_uid != 0 ||
       (st.st_mode & 0077) || st.st_size <= 0 || (uint64_t)st.st_size > max)
    {
        close(fd);
        errno = EINVAL;
        return -1;
    }

    return fd;
}

static int activation_flush_file(int dir,
                                 const char *name,
                                 uint64_t max)
{
    int fd = activation_file(dir, name, max);
    if(fd < 0)
    {
        return -1;
    }

    int rc = fsync(fd);
    int saved = errno;
    if(close(fd) && !rc)
    {
        return -1;
    }

    errno = saved;
    return rc;
}

static int check_prepared_for_boot(int root)
{
    int dir = openat(root, "prepared", O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if(dir < 0)
    {
        return error("no prepared update");
    }

    struct stat st;
    int rc = -1, fd = -1;
    plist_t p = NULL;
    char *xml = NULL, *expected = NULL;
    uint64_t ecid = 0, expected_len = 0;
    unsigned char live_ecid[8], live_nonce[32];

    if(fstat(dir, &st) || st.st_uid != 0 || (st.st_mode & 0077))
    {
        goto done;
    }

    fd = activation_file(dir, "Preparation.plist", META_MAX);
    if(fd < 0 || fstat(fd, &st))
    {
        goto done;
    }

    xml = malloc((size_t)st.st_size);
    if(!xml || read_exact(fd, xml, (size_t)st.st_size) || fsync(fd))
    {
        goto done;
    }

    plist_from_xml(xml, (uint32_t)st.st_size, &p);
    close(fd);
    fd = -1;

    if(!p || plist_get_node_type(p) != PLIST_DICT ||
       !str_is(p, "State", "PreparedUnverified") || !true_is(p, "RequiresBootVerification") ||
       get_uint(p, "ApECID", &ecid) || !ecid || get_data(p, "ApNonce", &expected, &expected_len) ||
       expected_len != sizeof(live_nonce))
    {
        goto done;
    }

    fd = open_device("/dev/ecid");
    if(fd < 0 || read_exact(fd, live_ecid, sizeof(live_ecid)))
    {
        goto done;
    }

    close(fd);
    fd = -1;
    if(decode_ecid(live_ecid) != ecid)
    {
        error("prepared update belongs to another device");
        goto done;
    }

    fd = open_device("/dev/apnonce");
    if(fd < 0 || read_exact(fd, live_nonce, sizeof(live_nonce)))
    {
        goto done;
    }

    close(fd);
    fd = -1;
    if(!nonzero_nonce(live_nonce) || memcmp(live_nonce, expected, sizeof(live_nonce)))
    {
        error("pending ApNonce changed; cancel and prepare again before activation");
        goto done;
    }

    for(int i = 0; i < COUNT; i++)
    {
        if(activation_flush_file(dir, spec[i].file, PAYLOAD_MAX + REPLY_MAX + 64))
        {
            goto done;
        }
    }

    for(int i = 0; extra[i]; i++)
    {
        if(!strcmp(extra[i], "raw.im4p") || !strcmp(extra[i], "Preparation.plist"))
        {
            continue;
        }

        if(activation_flush_file(dir, extra[i], 2ULL * REPLY_MAX + 64))
        {
            goto done;
        }
    }

    if(fsync(dir) || fsync(root) || syncfs(root))
    {
        goto done;
    }

    rc = 0;

done:
    if(fd >= 0)
    {
        close(fd);
    }

    close(dir);
    free(xml);
    free(expected);
    plist_free(p);
    if(rc)
    {
        error("prepared update preflight failed; no boot request made");
    }

    return rc;
}

static int request_update_boot(int root,
                               int modefd,
                               uint32_t mode)
{
    if(mode != OTA_MODE_NORMAL && mode != OTA_MODE_REQUESTED)
    {
        return error("installation in progress; refusing new boot request");
    }

    if(check_prepared_for_boot(root))
    {
        return -1;
    }

    if(mode == OTA_MODE_NORMAL && ota_mode_transition(modefd, OTA_MODE_NORMAL, OTA_MODE_REQUESTED))
    {
        perror("ota-update transition");
        return error("activation not confirmed; inspect OTA state before reboot");
    }

    puts("OTA boot requested. Rebooting into authenticated UpdateBrain.");
    fflush(NULL);
    sync();

    execl("/usr/bin/systemctl", "systemctl", "reboot", (char *)NULL);
    perror("systemctl reboot");
    return error("OTA request remains set; retry --install or reboot normally");
}

static void usage(void)
{
    fprintf(stderr, "usage: softwareupdated [--update [--server URL] [--allow-http]]\n"
                    "       softwareupdated --list [--server URL] [--allow-http]\n"
                    "       softwareupdated --download <build|latest> [--server URL] [--allow-http] [--stage-dir PATH]\n"
                    "       softwareupdated --prepare-build <build|latest> [--server URL] [--allow-http] [--stage-dir PATH]\n"
                    "       softwareupdated --prepare OTA.zip [--server URL] [--tss-url URL] [--allow-http] [--stage-dir PATH]\n"
                    "       server defaults to IMG4_SERVER or " SU_DEFAULT_SERVER ". TSS_URL overrides the derived TSS endpoint.\n"
                    "       Host tests only: --ecid N --nonce HEX (both required with a non-default --stage-dir).\n"
                    "       softwareupdated --status|--cancel [--stage-dir PATH]\n"
                    "       softwareupdated --install (request authenticated OTA boot, reboot)\n");
}

int main(int argc,
         char **argv)
{
    const char *archive = NULL, *url = NULL, *server = NULL, *ecid_s = NULL, *nonce_s = NULL, *path = DEFAULT_STAGE, *wanted = NULL;
    int allow_http = 0;

    if(argc == 2 && (!strcmp(argv[1], "--help") || !strcmp(argv[1], "-h")))
    {
        usage();
        return 0;
    }

    const char *op = argc < 2 ? "--update" : argv[1];
    int i = argc < 2 ? 1 : 2;
    int interactive = !strcmp(op, "--update");
    if(interactive && (!isatty(STDIN_FILENO) || geteuid() != 0))
    {
        error("interactive update requires root and a terminal; use --prepare-build for scripting");
        return 1;
    }
    int is_local = !strcmp(op, "--prepare");
    int is_build = !strcmp(op, "--prepare-build");
    int is_list = !strcmp(op, "--list");
    int is_download = !strcmp(op, "--download");
    int is_prepare = is_local || is_build || interactive;
    int network = is_prepare || is_list || is_download;
    int is_install = !strcmp(op, "--install");

    if(is_install && (argc != 2 || geteuid() != 0))
    {
        error("--install requires root and the default stage");
        return 1;
    }

    if(is_local || is_build || is_download)
    {
        if(i >= argc)
        {
            usage();
            return 2;
        }

        if(is_local)
        {
            archive = argv[i++];
        }
        else
        {
            wanted = argv[i++];
        }
    }
    else if(!interactive && !is_list && !is_install && strcmp(op, "--status") && strcmp(op, "--cancel"))
    {
        usage();
        return 2;
    }

    if(wanted && !valid_build(wanted))
    {
        usage();
        return 2;
    }

    for(; i < argc; i++)
    {
        if(!strcmp(argv[i], "--stage-dir") && i + 1 < argc && !is_list && !interactive)
        {
            path = argv[++i];
        }
        else if(network && !strcmp(argv[i], "--server") && i + 1 < argc && !server)
        {
            server = argv[++i];
        }
        else if(is_prepare && !strcmp(argv[i], "--tss-url") && i + 1 < argc && !url)
        {
            url = argv[++i];
        }
        else if(is_prepare && !interactive && !strcmp(argv[i], "--ecid") && i + 1 < argc && !ecid_s)
        {
            ecid_s = argv[++i];
        }
        else if(is_prepare && !interactive && !strcmp(argv[i], "--nonce") && i + 1 < argc && !nonce_s)
        {
            nonce_s = argv[++i];
        }
        else if(network && !strcmp(argv[i], "--allow-http"))
        {
            allow_http = 1;
        }
        else
        {
            usage();
            return 2;
        }
    }

    unsigned char nonce[32] = {0};
    uint64_t ecid = 0;
    char tss_url[1200];

    if(network)
    {
        if(!server)
        {
            server = getenv("IMG4_SERVER");
        }

        if(!server || !*server)
        {
            server = SU_DEFAULT_SERVER;
        }

        if(!su_origin(server, allow_http))
        {
            error("invalid server origin");
            return 2;
        }
    }

    if(is_prepare)
    {
        if(!url)
        {
            url = getenv("TSS_URL");
        }

        if(!url || !*url)
        {
            snprintf(tss_url, sizeof(tss_url), "%s/tss/controller?action=2", server);
            url = tss_url;
        }

        if(strncmp(url, "https://", 8) && !(allow_http && !strncmp(url, "http://", 7)))
        {
            error("TSS requires HTTPS (HTTP only with --allow-http for development)");
            return 2;
        }

        if(ecid_s || nonce_s)
        {
            char *end = NULL;
            errno = 0;
            if(!strcmp(path, DEFAULT_STAGE) || !ecid_s || !*ecid_s || *ecid_s == '-' || *ecid_s == '+' || parse_nonce(nonce_s, nonce))
            {
                usage();
                return 2;
            }

            unsigned long long v = strtoull(ecid_s, &end, 0);
            if(errno || end == ecid_s || *end || !v)
            {
                usage();
                return 2;
            }

            ecid = (uint64_t)v;
        }
    }

    if(is_prepare && strcmp(path, DEFAULT_STAGE) && !ecid)
    {
        error("device preparation requires the default stage; alternate stages require explicit host-test ECID and nonce");
        return 1;
    }

    if(is_list)
    {
        if(curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK)
        {
            return 1;
        }

        int rc = su_catalog(server, allow_http, NULL, NULL);
        curl_global_cleanup();
        return rc ? 1 : 0;
    }

    if(!strcmp(path, DEFAULT_STAGE) && geteuid() != 0)
    {
        error("root required for device staging");
        return 1;
    }

    int root = stage_root(path);
    if(root < 0)
    {
        error("unsafe or unavailable stage directory (must be private)");
        return 1;
    }

    int lock = lock_root(root);
    if(lock < 0)
    {
        close(root);
        error("cannot lock staging directory");
        return 1;
    }

    int rc = 0, modefd = -1;
    uint32_t mode = OTA_MODE_NORMAL;

    if(!strcmp(path, DEFAULT_STAGE))
    {
        modefd = ota_mode_open();
        if(modefd < 0 || ota_mode_get(modefd, &mode))
        {
            int saved = errno;
            const char *why = modefd < 0 ? "open /dev/nvram" : "read/parse /dev/nvram";
            if(modefd >= 0)
            {
                close(modefd);
            }

            modefd = -1;
            if(interactive || is_install || !strcmp(op, "--cancel"))
            {
                errno = saved;
                perror(why);
                error("cannot confirm OTA boot state; refusing activation or cancellation");
                rc = -1;
                goto finish;
            }

            if(is_prepare)
            {
                fprintf(stderr, "softwareupdated: warning: %s: %s; preparing only, no boot request\n",
                        why, strerror(saved));
            }
        }

        if(modefd >= 0 && mode != OTA_MODE_NORMAL &&
           (is_prepare || !strcmp(op, "--cancel")))
        {
            error("OTA boot pending or installing; staging is locked");
            rc = -1;
            goto finish;
        }
    }

    if(interactive)
    {
        struct stat st;
        unsigned char bytes[8];
        char current[65], answer[64];
        struct su_asset selected = {0};
        char downloaded[PATH_MAX];
        int fd = open_device("/dev/ecid");
        if(fd < 0){rc=-1;goto finish;}
        rc=read_exact(fd,bytes,sizeof(bytes));
        close(fd);
        if(rc || !decode_ecid(bytes)){rc=error("cannot identify device ECID");goto finish;}
        su_current_build(current);
        puts("Found local device in normal mode");
        printf("ECID: %" PRIu64 "\n",decode_ecid(bytes));
        printf("Product profile: %s\nInstalled build: %s\n\n",SU_PRODUCT_TYPE,*current?current:"unknown");
        if(!fstatat(root,"prepared",&st,AT_SYMLINK_NOFOLLOW))
        {
            puts("An update is already prepared. Use --status, --install or --cancel.");
            goto finish;
        }
        if(errno != ENOENT){rc=error("cannot inspect prepared update");goto finish;}
        if(curl_global_init(CURL_GLOBAL_DEFAULT)!=CURLE_OK){rc=-1;goto finish;}
        rc=su_catalog_mode(server,allow_http,NULL,&selected,1);
        if(rc == 1)
        {
            puts("No update selected.");
            rc=0;
            curl_global_cleanup();
            goto finish;
        }
        if(!rc)
        {
            printf("Selected build %s. Existing Data will be preserved.\n",selected.build);
            puts("Build ordering is not enforced; verify that this is the intended release.");
            if(su_prompt("Download and prepare this update? [y/N]: ",answer,sizeof(answer)) ||
               (strcmp(answer,"y") && strcmp(answer,"Y")))
            {
                puts("Cancelled.");
                curl_global_cleanup();
                goto finish;
            }
            rc=su_download(root,path,server,allow_http,&selected,downloaded);
            if(!rc)rc=prepare(root,downloaded,url,0,nonce,allow_http,selected.build);
        }
        curl_global_cleanup();
        if(!rc)
        {
            printf("\nBuild %s is prepared for trusted boot verification.\n",selected.build);
            puts("Save your work. The device will reboot into UpdateBrain.");
            if(!su_prompt("Install now? [y/N]: ",answer,sizeof(answer)) &&
               (!strcmp(answer,"y") || !strcmp(answer,"Y")))
                rc=request_update_boot(root,modefd,mode);
            else
                puts("Update prepared. Run softwareupdated --install when ready.");
        }
    }
    else if(is_install)
    {
        rc = request_update_boot(root, modefd, mode);
    }
    else if(network)
    {
        if(curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK)
        {
            rc = -1;
        }
        else
        {
            struct su_asset asset = {0};
            char downloaded[PATH_MAX];
            if(wanted)
            {
                rc = su_catalog(server, allow_http, wanted, &asset);
                if(!rc)
                {
                    rc = su_download(root, path, server, allow_http, &asset, downloaded);
                }

                if(!rc)
                {
                    archive = downloaded;
                }
            }

            if(!rc && is_prepare)
            {
                rc = prepare(root, archive, url, ecid, nonce, allow_http, wanted ? asset.build : NULL);
            }

            curl_global_cleanup();
        }
    }
    else if(!strcmp(op, "--cancel"))
    {
        rc = clean(root, ".preparing");
        if(!rc)
        {
            rc = clean(root, "prepared");
        }

        if(!rc)
        {
            puts("No prepared update. Cached downloads retained.");
        }
    }
    else
    {
        struct stat st;
        if(!fstatat(root, "prepared", &st, AT_SYMLINK_NOFOLLOW))
        {
            if(S_ISDIR(st.st_mode) && st.st_uid == geteuid() && !(st.st_mode & 0077))
            {
                puts("PreparedUnverified (requires trusted eBoot verification)");
            }
            else
            {
                rc = error("invalid prepared directory");
            }
        }
        else if(errno == ENOENT)
        {
            puts("No prepared update.");
        }
        else
        {
            rc = -1;
        }
    }

    if(!strcmp(op, "--status") && !strcmp(path, DEFAULT_STAGE))
    {
        if(modefd < 0)
        {
            puts("OTA mode: unavailable");
        }
        else
        {
            printf("OTA mode: %u (%s)\n", (unsigned)mode,
                   mode == 0 ? "normal" : mode == 1 ? "boot requested" : "installation in progress");
        }
    }

finish:
    if(modefd >= 0)
    {
        close(modefd);
    }

    close(lock);
    close(root);
    return rc ? 1 : 0;
}
