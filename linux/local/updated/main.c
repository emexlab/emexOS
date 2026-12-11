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

#include <errno.h>
#include <dirent.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/mount.h>
#include <sys/xattr.h>
#include <unistd.h>
#include <sys/reboot.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <sys/sysmacros.h>
#include <linux/fs.h>
#include "restore_img4.h"
#include <openssl/evp.h>
#include <openssl/crypto.h>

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

    /* Serialize cooperating userspace writers for the read/modify/write. */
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

/* Locate the existing common partition, without changing its header.
- CHRP: signature, checksum, big-endian size in 16-byte units, name[12]. */
static int ota_nvram_common(const uint8_t *buf,
                            size_t *start,
                            size_t *end)
{
    static const uint8_t common[12] = "common";
    for(size_t pos = 0; pos <= OTA_NVRAM_BYTES - 16;)
    {
        const uint8_t *h = buf + pos;
        size_t len = (((size_t)h[2] << 8) | h[3]) * 16;
        unsigned sum = h[0];
        for(size_t i = 2; i < 16; ++i)
        {
            sum += h[i];
            sum = (sum & 255U) + (sum >> 8);
        }

        if(len < 16 || len > OTA_NVRAM_BYTES - pos || sum != h[1])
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

/* Return the current value and either its byte offset or a free record slot.
- Refuse duplicate or malformed ota-update records. */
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
        rc = ota_nvram_scan(buf, mode, &value, &slot, &end);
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
    /* updated may clear a preflight request or finish a test transaction. */
    if(!((from == 1 && to == 0) || (from == 1 && to == 2) || (from == 2 && to == 0)))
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

    if(ota_nvram_read(fd, buf) || ota_nvram_scan(buf, &actual, &value, &slot, &end))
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
        /* Clearing is just a one-byte write; retain all other variables. */
        pos = value;
        len = 1;
        buf[pos] = (uint8_t)('0' + to);
    }
    else
    {
        errno = EINVAL;
        goto done;
    }

    /* The driver copies the entire request before any MMIO write and
- verifies changed words. Do not retry a short/failed write blindly. */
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

#ifndef MIGRATION_ROOT
#define MIGRATION_ROOT "/migration"
#endif

#ifndef DATA_ROOT
#define DATA_ROOT "/run/Data"
#endif

#define MAX_FILE    (16U * 1024U * 1024U)
#define MAX_ENTRIES 4096

/* Only release-authored, relative etc paths are accepted. */
static int valid_path(const char *p)
{
    if(strncmp(p, "etc/", 4) || strlen(p) >= PATH_MAX)
    {
        return 0;
    }

    for(const char *s = p; *s;)
    {
        const char *end = strchr(s, '/');
        size_t n = end ? (size_t)(end - s) : strlen(s);
        if(!n || n > NAME_MAX || (n == 1 && s[0] == '.') ||
           (n == 2 && s[0] == '.' && s[1] == '.'))
        {
            return 0;
        }

        for(size_t i = 0; i < n; ++i)
        {
            unsigned char c = (unsigned char)s[i];
            if(!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                 (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.' || c == '+'))
            {
                return 0;
            }
        }

        if(!end)
        {
            return 1;
        }

        s = end + 1;
    }

    return 0;
}

static int trusted_dir(int fd)
{
    struct stat st;
    if(fstat(fd, &st) || !S_ISDIR(st.st_mode) || st.st_uid != 0 || (st.st_mode & 0022))
    {
        errno = EPERM;
        return -1;
    }

    return 0;
}

/* Resolve every directory relative to an open descriptor, never through links. */
static int parent_fd(int root,
                     const char *path,
                     int create,
                     char name[NAME_MAX + 1])
{
    char copy[PATH_MAX];
    if(!valid_path(path))
    {
        errno = EINVAL;
        return -1;
    }

    strcpy(copy, path);
    char *last = strrchr(copy, '/');
    strcpy(name, last + 1);
    *last = '\0';

    int fd = dup(root);
    if(fd < 0)
    {
        return -1;
    }

    char *save = NULL;
    for(char *part = strtok_r(copy, "/", &save); part; part = strtok_r(NULL, "/", &save))
    {
        int next = openat(fd, part, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        if(next < 0 && errno == ENOENT && create)
        {
            if(mkdirat(fd, part, 0755) && errno != EEXIST)
            {
                goto fail;
            }

            if(fsync(fd))
            {
                goto fail;
            }

            next = openat(fd, part, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        }

        if(next < 0)
        {
            goto fail;
        }

        if(trusted_dir(next))
        {
            close(next);
            goto fail;
        }

        close(fd);
        fd = next;
    }

    return fd;

fail:
    {
        int saved = errno;
        close(fd);
        errno = saved;
        return -1;
    }
}

static int write_all(int fd,
                     const unsigned char *p,
                     size_t n)
{
    while(n)
    {
        ssize_t w = write(fd, p, n);
        if(w < 0 && errno == EINTR)
        {
            continue;
        }

        if(w <= 0)
        {
            if(!w)
            {
                errno = EIO;
            }

            return -1;
        }

        p += w;
        n -= (size_t)w;
    }

    return 0;
}

/* Only explicitly selected regular configuration files may be upgraded.
- Account databases, host identity and key material are never candidates for
- generic default replacement. The list is deliberately conservative. */
static int protected_config(const char *path)
{
    static const char *names[] = {
        "etc/passwd", "etc/group", "etc/shadow", "etc/gshadow",
        "etc/passwd-", "etc/group-", "etc/shadow-", "etc/gshadow-",
        "etc/machine-id", "etc/hostname", "etc/hosts", "etc/fstab",
        "etc/crypttab", "etc/sudoers", "etc/subuid", "etc/subgid",
        "etc/resolv.conf", "etc/localtime", NULL
    };
    static const char *prefixes[] = {
        "etc/ssh/", "etc/pam.d/", "etc/sudoers.d/", "etc/security/",
        "etc/ssl/private/", "etc/NetworkManager/system-connections/",
        "etc/systemd/system/", NULL
    };

    for(size_t i = 0; names[i]; ++i)
    {
        if(!strcmp(path, names[i]))
        {
            return 1;
        }
    }

    for(size_t i = 0; prefixes[i]; ++i)
    {
        if(!strncmp(path, prefixes[i], strlen(prefixes[i])))
        {
            return 1;
        }
    }

    return 0;
}

static int regular_default(int fd,
                           struct stat *st)
{
    if(fd < 0 || fstat(fd, st))
    {
        return -1;
    }

    if(!S_ISREG(st->st_mode) || st->st_uid || st->st_gid ||
       (st->st_mode & 07022) || st->st_size < 0 ||
       (uint64_t)st->st_size > MAX_FILE)
    {
        errno = EPERM;
        return -1;
    }

    return 0;
}

/* 1 equal, 0 different, -1 I/O error. No change to either file offset. */
static int equal_default(int a,
                         int b,
                         off_t size)
{
    unsigned char x[8192], y[8192];
    for(off_t off = 0; off < size;)
    {
        size_t n = size - off > (off_t)sizeof(x) ? sizeof(x) : (size_t)(size - off);
        ssize_t nx, ny;

        do
        {
            nx = pread(a, x, n, off);
        } while(nx < 0 && errno == EINTR);

        do
        {
            ny = pread(b, y, n, off);
        } while(ny < 0 && errno == EINTR);

        if(nx != (ssize_t)n || ny != (ssize_t)n)
        {
            errno = EIO;
            return -1;
        }

        if(memcmp(x, y, n))
        {
            return 0;
        }

        off += (off_t)n;
    }

    return 1;
}

/* 0 add/planned, 1 preserve, 2 upgrade/planned, -1 error.
- upgrade=1 requires an authenticated previous default in /migration/previous.
- Do not interpret absence as permission to recreate an intentionally deleted
- file. A plain add-only entry must be used for newly introduced defaults. */
static int migrate_one(int source,
                       int previous,
                       int data,
                       const char *path,
                       int upgrade,
                       int apply)
{
    char name[NAME_MAX + 1], destname[NAME_MAX + 1], oldname[NAME_MAX + 1], temp[80];
    int sp = -1, dp = -1, op = -1, in = -1, old = -1, current = -1, out = -1;
    int rc = -1, temp_created = 0, replace = 0;
    struct stat st, base, existing, opened, again;

    if(protected_config(path))
    {
        errno = EPERM;
        goto done;
    }

    sp = parent_fd(source, path, 0, name);
    if(sp < 0)
    {
        goto done;
    }

    in = openat(sp, name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if(regular_default(in, &st))
    {
        goto done;
    }

    if(upgrade)
    {
        if(previous < 0)
        {
            errno = ENOENT;
            goto done;
        }

        op = parent_fd(previous, path, 0, oldname);
        if(op < 0)
        {
            goto done;
        }

        old = openat(op, oldname, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
        if(regular_default(old, &base))
        {
            goto done;
        }
    }

    dp = parent_fd(data, path, 0, destname);
    if(dp < 0)
    {
        if(errno != ENOENT)
        {
            goto done;
        }

        if(upgrade)
        {
            rc = 1;
            goto done;
        }

        if(!apply)
        {
            rc = 0;
            goto done;
        }

        dp = parent_fd(data, path, 1, destname);
        if(dp < 0)
        {
            goto done;
        }
    }

    if(!fstatat(dp, destname, &existing, AT_SYMLINK_NOFOLLOW))
    {
        if(!upgrade || !S_ISREG(existing.st_mode) || existing.st_nlink != 1 ||
           existing.st_uid != base.st_uid || existing.st_gid != base.st_gid ||
           (existing.st_mode & 07777) != (base.st_mode & 07777) ||
           existing.st_size != base.st_size)
        {
            rc = 1;
            goto done;
        }

        current = openat(dp, destname, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
        if(current < 0 || fstat(current, &opened))
        {
            goto done;
        }

        if(opened.st_dev != existing.st_dev || opened.st_ino != existing.st_ino ||
           opened.st_nlink != 1)
        {
            errno = EAGAIN;
            goto done;
        }

        /* Preserve ACLs, security labels, extended attributes and other local
- metadata: the signed baseline archive only models mode and bytes. */
        ssize_t attrs = flistxattr(current, NULL, 0);
        if(attrs != 0)
        {
            rc = 1;
            goto done;
        }

        int eq = equal_default(current, old, base.st_size);
        if(eq < 0)
        {
            goto done;
        }

        if(!eq)
        {
            rc = 1;
            goto done;
        }

        if(st.st_size == base.st_size && (st.st_mode & 07777) == (base.st_mode & 07777))
        {
            eq = equal_default(in, old, base.st_size);
            if(eq < 0)
            {
                goto done;
            }

            if(eq)
            {
                rc = 1;
                goto done;
            }
        }

        replace = 1;
    }
    else
    {
        if(errno != ENOENT)
        {
            goto done;
        }

        if(upgrade)
        {
            rc = 1;
            goto done;
        }
    }

    if(!apply)
    {
        rc = replace ? 2 : 0;
        goto done;
    }

    for(unsigned i = 0; i < 128; ++i)
    {
        snprintf(temp, sizeof(temp), ".shira-update-%ld-%u", (long)getpid(), i);
        out = openat(dp, temp, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
        if(out >= 0)
        {
            temp_created = 1;
            break;
        }

        if(errno != EEXIST)
        {
            goto done;
        }
    }

    if(out < 0)
    {
        goto done;
    }

    unsigned char buf[65536];
    size_t total = 0;
    for(;;)
    {
        ssize_t n = read(in, buf, sizeof(buf));
        if(n < 0 && errno == EINTR)
        {
            continue;
        }

        if(n < 0)
        {
            goto done;
        }

        if(!n)
        {
            break;
        }

        if((size_t)n > MAX_FILE - total)
        {
            errno = EFBIG;
            goto done;
        }

        if(write_all(out, buf, (size_t)n))
        {
            goto done;
        }

        total += (size_t)n;
    }

    if(total != (size_t)st.st_size)
    {
        errno = EIO;
        goto done;
    }

    if(fchown(out, 0, 0) || fchmod(out, st.st_mode & 0777) || fsync(out))
    {
        goto done;
    }

    if(close(out))
    {
        out = -1;
        goto done;
    }

    out = -1;
    if(replace)
    {
        /* Offline UpdateBrain only. Recheck identity, bytes and metadata
- immediately before publishing the replacement. */
        if(fstatat(dp, destname, &again, AT_SYMLINK_NOFOLLOW) ||
           again.st_dev != existing.st_dev || again.st_ino != existing.st_ino ||
           again.st_nlink != 1 || again.st_uid != base.st_uid || again.st_gid != base.st_gid ||
           again.st_size != base.st_size || (again.st_mode & 07777) != (base.st_mode & 07777) ||
           flistxattr(current, NULL, 0) != 0 || equal_default(current, old, base.st_size) != 1)
        {
            errno = EAGAIN;
            goto done;
        }

        if(renameat(dp, temp, dp, destname))
        {
            goto done;
        }

        temp_created = 0;
    }
    else if(linkat(dp, temp, dp, destname, 0))
    {
        if(errno == EEXIST)
        {
            rc = 1;
        }

        goto done;
    }

    if(fsync(dp))
    {
        goto done;
    }

    rc = replace ? 2 : 0;

done:
    {
        int saved = errno;
        if(out >= 0)
        {
            close(out);
        }

        if(temp_created && (unlinkat(dp, temp, 0) || fsync(dp)) && rc >= 0)
        {
            saved = errno;
            rc = -1;
        }

        if(current >= 0)
        {
            close(current);
        }

        if(old >= 0)
        {
            close(old);
        }

        if(op >= 0)
        {
            close(op);
        }

        if(in >= 0)
        {
            close(in);
        }

        if(dp >= 0)
        {
            close(dp);
        }

        if(sp >= 0)
        {
            close(sp);
        }

        errno = saved;
        return rc;
    }
}

static int run_migration(int apply)
{
    int rc = 1, root = -1, source = -1, previous = -1, data = -1, policy = -1;
    FILE *f = NULL;
    char *paths[MAX_ENTRIES] = {0};
    unsigned char upgrades[MAX_ENTRIES] = {0};
    size_t added = 0, upgraded = 0, preserved = 0;
    size_t count = 0;
    char line[PATH_MAX + 10];

    if(geteuid() != 0)
    {
        fprintf(stderr, "updated: root required\n");
        return 1;
    }

    root = open(MIGRATION_ROOT, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    data = open(DATA_ROOT, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if(root < 0 || data < 0 || trusted_dir(root) || trusted_dir(data))
    {
        goto done;
    }

#ifndef UPDATED_HOST_TEST
    /* The authenticated installer must mount the actual Data volume here.
       Do not mistake an empty RAM-backed mountpoint for persistent Data. */
    struct stat target_st, parent_st;
    int parent = openat(data, "..", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if(parent < 0)
    {
        goto done;
    }

    int mount_ok = !fstat(data, &target_st) && !fstat(parent, &parent_st) &&
                   target_st.st_dev != parent_st.st_dev;
    close(parent);
    if(!mount_ok)
    {
        errno = ENODEV;
        goto done;
    }
#endif

    source = openat(root, "defaults", O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    previous = openat(root, "previous", O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if(previous < 0 && errno != ENOENT)
    {
        goto done;
    }

    if(previous >= 0 && trusted_dir(previous))
    {
        goto done;
    }

    policy = openat(root, "paths", O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    struct stat st;
    if(source < 0 || policy < 0 || trusted_dir(source) || fstat(policy, &st) ||
       !S_ISREG(st.st_mode) || st.st_uid || (st.st_mode & 0022) || st.st_size > MAX_FILE)
    {
        goto done;
    }

    f = fdopen(policy, "r");
    if(!f)
    {
        goto done;
    }

    policy = -1;

    /* Validate the complete policy and all source files before modifying Data. */
    while(fgets(line, sizeof(line), f))
    {
        size_t n = strlen(line);
        if(!n || line[n - 1] != '\n')
        {
            errno = EINVAL;
            goto done;
        }

        line[--n] = '\0';
        if(!n || line[0] == '#')
        {
            continue;
        }

        char *path = line;
        int upgrade = !strncmp(path, "upgrade ", 8);
        if(upgrade)
        {
            path += 8;
        }

        if(!valid_path(path) || protected_config(path) || count == MAX_ENTRIES || (upgrade && previous < 0))
        {
            errno = EINVAL;
            goto done;
        }

        for(size_t i = 0; i < count; ++i)
        {
            if(!strcmp(paths[i], path))
            {
                errno = EINVAL;
                goto done;
            }
        }

        upgrades[count] = (unsigned char)upgrade;
        paths[count] = strdup(path);
        if(!paths[count])
        {
            goto done;
        }

        ++count;
    }

    if(ferror(f))
    {
        goto done;
    }

    for(size_t i = 0; i < count; ++i)
    {
        if(migrate_one(source, previous, data, paths[i], upgrades[i], 0) < 0)
        {
            fprintf(stderr, "updated: preflight %s: %s\n", paths[i], strerror(errno));
            goto done;
        }
    }

    for(size_t i = 0; i < count; ++i)
    {
        int result = migrate_one(source, previous, data, paths[i], upgrades[i], apply);
        if(result < 0)
        {
            fprintf(stderr, "updated: %s: %s\n", paths[i], strerror(errno));
            goto done;
        }

        if(result == 1)
        {
            preserved++;
        }
        else if(result == 2)
        {
            upgraded++;
        }
        else
        {
            added++;
        }

        printf("%s %s\n", result == 1 ? "Preserve" : result == 2 ? (apply ? "Upgraded" : "Would upgrade") : (apply ? "Installed" : "Would install"), paths[i]);
    }

    if(apply && syncfs(data))
    {
        goto done;
    }

    printf("updated: Data migration: %zu added, %zu upgraded, %zu preserved (%s)\n", added, upgraded, preserved, apply ? "applied" : "plan");
    rc = 0;

done:
    if(rc)
    {
        fprintf(stderr, "updated: migration stopped: %s\n", strerror(errno));
    }

    for(size_t i = 0; i < count; ++i)
    {
        free(paths[i]);
    }

    if(f)
    {
        fclose(f);
    }

    if(policy >= 0)
    {
        close(policy);
    }

    if(source >= 0)
    {
        close(source);
    }

    if(previous >= 0)
    {
        close(previous);
    }

    if(data >= 0)
    {
        close(data);
    }

    if(root >= 0)
    {
        close(root);
    }

    return rc;
}

/* OTA installer. Reuse the same authenticated verifier as restored.
- Destructive installation is opt-in for disposable VM tests only.
- A single System/Firmware slot cannot be made power-loss atomic here. */
#define OTA_SYSTEM_BYTES UINT64_C(2147483648)
#define OTA_FW_LIMIT     (32U * 1024U * 1024U)
#define OTA_FW_TOTAL     (48U * 1024U * 1024U)
#define OTA_META_MAX     65536U
#define OTA_IO           (1024U * 1024U)
#define OTA_FW_ROOT      "/run/Firmware"

static int progress_fd = -1, label_fd = -1;

static void ui(unsigned progress,
               const char *label)
{
    uint32_t v = progress;
    if(progress_fd >= 0 && write(progress_fd, &v, sizeof(v)) != sizeof(v))
    {
        perror("updated: restore-progress");
        close(progress_fd);
        progress_fd = -1;
    }

    if(label && label_fd >= 0 && write(label_fd, label, strlen(label)) != (ssize_t)strlen(label))
    {
        perror("updated: restore-label");
        close(label_fd);
        label_fd = -1;
    }

    if(label && progress_fd < 0)
    {
        fprintf(stderr, "updated: %s (%u%%)\n", label, progress / 10);
    }
}

static void ui_init(void)
{
    progress_fd = open("/dev/restore-progress", O_WRONLY | O_CLOEXEC | O_NOFOLLOW);
    label_fd = open("/dev/restore-label", O_WRONLY | O_CLOEXEC | O_NOFOLLOW);
    ui(0, "Preparing update...");
}

static int read_at(int fd,
                   void *p,
                   size_t n,
                   uint64_t off)
{
    uint8_t *b = p;
    while(n)
    {
        ssize_t got = pread(fd, b, n, (off_t)off);
        if(got < 0 && errno == EINTR)
        {
            continue;
        }

        if(got <= 0)
        {
            if(!got)
            {
                errno = EIO;
            }

            return -1;
        }

        b += got;
        n -= (size_t)got;
        off += (uint64_t)got;
    }

    return 0;
}

static int read_exact(int fd,
                      void *p,
                      size_t n)
{
    uint8_t *b = p;
    while(n)
    {
        ssize_t got = read(fd, b, n);
        if(got < 0 && errno == EINTR)
        {
            continue;
        }

        if(got <= 0)
        {
            if(!got)
            {
                errno = EIO;
            }

            return -1;
        }

        b += got;
        n -= (size_t)got;
    }

    return 0;
}

static int read_pin(int fd,
                    uint8_t pin[64])
{
    struct stat st;
    uint8_t extra;
    if(fstat(fd, &st) || !S_ISCHR(st.st_mode) || read_exact(fd, pin, 64) ||
       read(fd, &extra, 1) != 0 || !memcmp(pin, (uint8_t[64]){0}, 64))
    {
        errno = EPERM;
        return -1;
    }

    return 0;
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
/* Portable permutation for host tests only. */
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

/* Check the actual selected backend before processing a firmware archive.
- Includes a full rate block, fragmented updates and a second squeeze block. */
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

static int pending_matches(const struct emex64_img4_device *dev)
{
    int fd = open("/dev/apnonce", O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    uint8_t nonce[32], hash[64];
    struct stat st;
    int ok = fd >= 0 && !fstat(fd, &st) && S_ISCHR(st.st_mode) &&
             !read_exact(fd, nonce, sizeof(nonce)) && memcmp(nonce, (uint8_t[32]){0}, 32);

    if(ok)
    {
        struct su_shake256 sha;
        su_shake_init(&sha);
        su_shake_update(&sha, nonce, sizeof(nonce));
        su_shake_final(&sha, hash, sizeof(hash));
        ok = !CRYPTO_memcmp(hash, dev->nonce_hash, sizeof(hash));
    }

    if(fd >= 0)
    {
        close(fd);
    }

    if(!ok)
    {
        errno = EPERM;
    }

    return ok ? 0 : -1;
}

/* Check the block node's own kernel-provided partition identity and size. */
static int partition(const char *path,
                     const char *name,
                     uint64_t exact)
{
    struct stat st;
    uint64_t size = 0;
    int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if(fd < 0)
    {
        return -1;
    }

    int rc = -1;
    if(fstat(fd, &st) || !S_ISBLK(st.st_mode) || ioctl(fd, BLKGETSIZE64, &size) ||
       !size || (exact && exact != size))
    {
        goto done;
    }

    char sys[128], expected[128], line[256];
    snprintf(sys, sizeof(sys), "/sys/dev/block/%u:%u/uevent", major(st.st_rdev), minor(st.st_rdev));
    FILE *f = fopen(sys, "r");
    if(!f)
    {
        goto done;
    }

    snprintf(expected, sizeof(expected), "PARTNAME=%s\n", name);
    int label = 0, device = 0;
    while(fgets(line, sizeof(line), f))
    {
        if(!strcmp(line, expected))
        {
            label = 1;
        }

        if(!strncmp(line, "DEVNAME=", 8))
        {
            size_t n = strlen(line);
            if(n && line[n - 1] == '\n')
            {
                line[n - 1] = 0;
            }

            if(!strcmp(line + 8, path + 5))
            {
                device = 1;
            }
        }
    }

    if(label && device && !ferror(f))
    {
        rc = 0;
    }

    fclose(f);

done:
    close(fd);
    if(rc)
    {
        errno = ENODEV;
    }

    return rc;
}

static int staged_file(int dir,
                       const char *name,
                       uint64_t max,
                       uint64_t *size)
{
    int fd = openat(dir, name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    struct stat st;
    if(fd < 0)
    {
        return -1;
    }

    if(fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_uid || (st.st_mode & 0022) ||
       st.st_size <= 0 || (uint64_t)st.st_size > max)
    {
        close(fd);
        errno = EINVAL;
        return -1;
    }

    *size = (uint64_t)st.st_size;
    return fd;
}

static int verify_boot_manifest(int dir,
                                const uint8_t pin[64])
{
    uint64_t n;
    int fd = staged_file(dir, "BootManifest.im4m", OTA_META_MAX, &n);
    uint8_t buf[4096], digest[64];
    struct su_shake256 sha;

    if(fd < 0)
    {
        return -1;
    }

    su_shake_init(&sha);
    for(uint64_t off = 0; off < n;)
    {
        size_t len = n - off > sizeof(buf) ? sizeof(buf) : (size_t)(n - off);
        if(read_at(fd, buf, len, off))
        {
            close(fd);
            return -1;
        }

        su_shake_update(&sha, buf, len);
        off += len;
    }

    close(fd);
    su_shake_final(&sha, digest, sizeof(digest));
    if(CRYPTO_memcmp(digest, pin, 64))
    {
        errno = EBADMSG;
        return -1;
    }

    return 0;
}

/* Read only DER tag/length; the restore verifier authenticates the metadata. */
static int der_field(int fd,
                     uint64_t *pos,
                     uint64_t limit,
                     uint8_t tag,
                     uint64_t *end)
{
    uint8_t h[2], b[8];
    uint64_t len;

    if(*pos > limit || limit - *pos < 2 || read_at(fd, h, 2, *pos) || h[0] != tag)
    {
        return -1;
    }

    *pos += 2;
    len = h[1];
    if(h[1] & 0x80)
    {
        unsigned n = h[1] & 127;
        len = 0;
        if(!n || n > sizeof(b) || n > limit - *pos || read_at(fd, b, n, *pos) || !b[0])
        {
            return -1;
        }

        for(unsigned i = 0; i < n; i++)
        {
            len = (len << 8) | b[i];
        }

        *pos += n;
        if(len < 128)
        {
            return -1;
        }
    }

    if(len > limit - *pos)
    {
        return -1;
    }

    *end = *pos + len;
    return 0;
}

static int der_string(int fd,
                      uint64_t *pos,
                      uint64_t limit,
                      const char *s)
{
    uint64_t end;
    uint8_t b[4];
    if(der_field(fd, pos, limit, 0x16, &end) || end - *pos != 4 || read_at(fd, b, 4, *pos) || memcmp(b, s, 4))
    {
        return -1;
    }

    *pos = end;
    return 0;
}

struct system_image {
    int fd;
    uint64_t raw;
    uint64_t offset;
    size_t prefix_size;
    size_t start;
    uint8_t prefix[OTA_META_MAX];
    uint8_t expected[64];
};

static int system_metadata(struct system_image *s,
                           uint64_t size,
                           const uint8_t pin[64],
                           struct emex64_img4_device *dev)
{
    uint64_t pos = 0, outer, im4p, end, ctxend;
    uint8_t tail[OTA_META_MAX];

    if(der_field(s->fd, &pos, size, 0x30, &outer) || outer != size ||
       der_string(s->fd, &pos, outer, "IMG4") || der_field(s->fd, &pos, outer, 0x30, &im4p) ||
       der_string(s->fd, &pos, im4p, "IM4P") || der_string(s->fd, &pos, im4p, "syst") ||
       der_field(s->fd, &pos, im4p, 0x16, &end))
    {
        goto bad;
    }

    pos = end;
    if(der_field(s->fd, &pos, im4p, 0x04, &end) || end != im4p ||
       end <= pos || end - pos > OTA_SYSTEM_BYTES || (end - pos) % 4096 || pos > OTA_META_MAX ||
       size - end > OTA_META_MAX || size == end)
    {
        goto bad;
    }

    s->offset = pos;
    s->raw = end - pos;
    s->prefix_size = (size_t)pos;
    pos = end;

    if(der_field(s->fd, &pos, outer, 0xa0, &ctxend) || ctxend != outer || pos == ctxend ||
       read_at(s->fd, s->prefix, s->prefix_size, 0) || read_at(s->fd, tail, (size_t)(size - end), end) ||
       restore_system_metadata(s->prefix, s->prefix_size, tail, (size_t)(size - end), s->raw, pin, dev, &s->start, s->expected) ||
       s->start >= s->prefix_size)
    {
        goto bad;
    }

    return 0;

bad:
    errno = EINVAL;
    return -1;
}

/* Hash the authenticated full IM4P prefix plus the raw System bytes.
- Never trust a transport checksum, BuildManifest.plist or an unsigned size. */
static int system_stream(struct system_image *s,
                         int source,
                         uint64_t offset,
                         int target,
                         unsigned lo,
                         unsigned hi)
{
    uint8_t *buf = malloc(OTA_IO), digest[64];
    struct su_shake256 sha;
    int rc = -1;

    if(!buf)
    {
        goto done;
    }

    su_shake_init(&sha);
    su_shake_update(&sha, s->prefix + s->start, s->prefix_size - s->start);
    unsigned shown = lo;

    for(uint64_t off = 0; off < s->raw;)
    {
        size_t n = s->raw - off > OTA_IO ? OTA_IO : (size_t)(s->raw - off);
        if(read_at(source, buf, n, offset + off))
        {
            goto done;
        }

        su_shake_update(&sha, buf, n);
        if(target >= 0 && write_all(target, buf, n))
        {
            goto done;
        }

        off += n;
        unsigned p = lo + (unsigned)((uint64_t)(hi - lo) * off / s->raw);
        if(p != shown)
        {
            ui(p, NULL);
            shown = p;
        }
    }

    su_shake_final(&sha, digest, sizeof(digest));
    if(CRYPTO_memcmp(digest, s->expected, 64))
    {
        errno = EBADMSG;
        goto done;
    }

    rc = 0;

done:
    free(buf);
    return rc;
}

struct ota_fw {
    const char *source;
    const char *type;
    const char *dest;
    const char *temp;
    uint8_t *bytes;
    size_t size;
};

static struct ota_fw fw[] = {
    { "eBoot.img4",       "ebot", "eboot.img4",       "eboot.img4.ota-new",       NULL, 0 },
    { "BootLogo.img4",    "logo", "emexlogo.img4",    "emexlogo.img4.ota-new",    NULL, 0 },
    { "KernelCache.img4", "krnl", "kernelcache.img4", "kernelcache.img4.ota-new", NULL, 0 },
    { "LLB.img4",         "illb", "llb.img4",         "llb.img4.ota-new",         NULL, 0 },
};

#define OTA_FW_COUNT (sizeof(fw) / sizeof(fw[0]))

static int verify_firmware(int dir,
                           const uint8_t pin[64],
                           struct emex64_img4_device *dev)
{
    uint64_t total = 0;
    for(size_t i = 0; i < OTA_FW_COUNT; i++)
    {
        uint64_t size;
        int fd = staged_file(dir, fw[i].source, OTA_FW_LIMIT, &size);
        if(fd < 0)
        {
            return -1;
        }

        if(size > OTA_FW_TOTAL - total)
        {
            close(fd);
            errno = EFBIG;
            return -1;
        }

        fw[i].size = (size_t)size;
        fw[i].bytes = malloc(fw[i].size);
        int bad = !fw[i].bytes || read_at(fd, fw[i].bytes, fw[i].size, 0) ||
                  restore_img4_verify(fw[i].bytes, fw[i].size, fw[i].type, pin, dev);
        close(fd);
        if(bad)
        {
            errno = EBADMSG;
            return -1;
        }

        total += size;
        ui(25 + (unsigned)(75 * (i + 1) / OTA_FW_COUNT), NULL);
    }

    return 0;
}

#if defined(UPDATED_EXPERIMENTAL_SINGLE_SLOT) || defined(UPDATED_HOST_TEST)
/* Remove only the updater's private directory, relative to the mounted Data
- volume. Never follow symlinks or descend onto another filesystem. */
static int remove_update_tree(int parent,
                              const char *name,
                              dev_t device,
                              unsigned depth)
{
    struct stat st, opened, current;
    if(depth > 16)
    {
        errno = ELOOP;
        return -1;
    }

    if(fstatat(parent, name, &st, AT_SYMLINK_NOFOLLOW))
    {
        return errno == ENOENT ? 0 : -1;
    }

    if(st.st_dev != device)
    {
        errno = EXDEV;
        return -1;
    }

    if(!S_ISDIR(st.st_mode))
    {
        if(!depth)
        {
            errno = ENOTDIR;
            return -1;
        }

        /* Unlink a symlink itself, never its target. */
        return unlinkat(parent, name, 0);
    }

    int fd = openat(parent, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if(fd < 0)
    {
        return -1;
    }

    if(trusted_dir(fd) || fstat(fd, &opened) || opened.st_dev != device ||
       opened.st_ino != st.st_ino || (!depth && (opened.st_mode & 0077)))
    {
        close(fd);
        errno = EPERM;
        return -1;
    }

    DIR *dir = fdopendir(fd);
    if(!dir)
    {
        int saved = errno;
        close(fd);
        errno = saved;
        return -1;
    }

    int rc = -1;
    for(;;)
    {
        errno = 0;
        struct dirent *entry = readdir(dir);
        if(!entry)
        {
            if(errno)
            {
                goto done;
            }

            break;
        }

        if(!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, ".."))
        {
            continue;
        }

        if(remove_update_tree(fd, entry->d_name, device, depth + 1))
        {
            goto done;
        }
    }

    if(fsync(fd) || fstatat(parent, name, &current, AT_SYMLINK_NOFOLLOW))
    {
        goto done;
    }

    if(current.st_dev != opened.st_dev || current.st_ino != opened.st_ino)
    {
        errno = EBUSY;
        goto done;
    }

    if(unlinkat(parent, name, AT_REMOVEDIR) || fsync(parent))
    {
        goto done;
    }

    rc = 0;

done:
    {
        int saved = errno;
        if(closedir(dir) && !rc)
        {
            saved = errno;
            rc = -1;
        }

        errno = saved;
        return rc;
    }
}

static int cleanup_softwareupdate(int data)
{
    struct stat st;
    if(trusted_dir(data) || fstat(data, &st))
    {
        return -1;
    }

    if(remove_update_tree(data, "SoftwareUpdate", st.st_dev, 0))
    {
        return -1;
    }

    return syncfs(data);
}
#endif

#ifdef UPDATED_EXPERIMENTAL_SINGLE_SLOT
static int stage_firmware(int dir)
{
    uint8_t buf[65536];
    for(size_t i = 0; i < OTA_FW_COUNT; i++)
    {
        struct stat st;
        if(fstatat(dir, fw[i].dest, &st, AT_SYMLINK_NOFOLLOW) || !S_ISREG(st.st_mode) || st.st_uid)
        {
            return -1;
        }

        int fd = openat(dir, fw[i].temp, O_RDWR | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0644);
        if(fd < 0)
        {
            return -1;
        }

        int bad = write_all(fd, fw[i].bytes, fw[i].size) || fsync(fd);
        for(size_t off = 0; !bad && off < fw[i].size;)
        {
            size_t n = fw[i].size - off > sizeof(buf) ? sizeof(buf) : fw[i].size - off;
            bad = read_at(fd, buf, n, off) || memcmp(buf, fw[i].bytes + off, n);
            off += n;
        }

        if(close(fd))
        {
            bad = 1;
        }

        if(bad)
        {
            return -1;
        }
    }

    return fsync(dir) || syncfs(dir) ? -1 : 0;
}

static int publish_firmware(int dir)
{
    /* LLB last, but this is not an atomic multi-file/nonce transaction. */
    for(size_t i = 0; i < OTA_FW_COUNT; i++)
    {
        if(renameat(dir, fw[i].temp, dir, fw[i].dest) || fsync(dir) || syncfs(dir))
        {
            return -1;
        }

        ui(875 + (unsigned)(75 * (i + 1) / OTA_FW_COUNT), NULL);
    }

    return 0;
}
#endif

static int install_ota(void)
{
    int rc = -1, auth = -1, current = -1, nv = -1, data = -1, root = -1, dir = -1;
    int system = -1, firmware = -1, data_mounted = 0, fw_mounted = 0;
    struct system_image *s = calloc(1, sizeof(*s));
    struct emex64_img4_device dev = {0};
    uint8_t pin[64], running[64];
    uint32_t mode;
    uint64_t size;
    const char *why = "trusted handoff unavailable";

    if(!s)
    {
        goto done;
    }

    s->fd = -1;
    why = "SHAKE256 self-test failed";
    if(su_shake_selftest())
    {
        goto done;
    }

    why = "trusted handoff unavailable";
    auth = open("/dev/install-im4m", O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    current = open("/dev/im4m", O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if(auth < 0 || current < 0 || read_pin(auth, pin) || read_pin(current, running) ||
       !memcmp(pin, running, 64) || ioctl(auth, EMEX64_IM4M_GET_DEVICE, &dev) || !dev.ecid || pending_matches(&dev))
    {
        goto done;
    }

    why = "OTA request missing or installation interrupted";
    nv = ota_mode_open();
    if(nv < 0 || ota_mode_get(nv, &mode) || mode != OTA_MODE_REQUESTED)
    {
        goto done;
    }

    why = "partition identity or size mismatch";
    for(int tries = 0;; tries++)
    {
        if(!partition("/dev/nandp1", "Firmware", 64U * 1024U * 1024U) &&
           !partition("/dev/nandp2", "System", OTA_SYSTEM_BYTES) &&
           !partition("/dev/nandp3", "Data", 0))
        {
            break;
        }

        if(tries == 15)
        {
            goto done;
        }

        sleep(1);
    }

    why = "cannot mount Data read-only";
    if(mount("tmpfs", "/run", "tmpfs", MS_NOSUID | MS_NODEV | MS_NOEXEC, "mode=0755") ||
       mkdir(DATA_ROOT, 0700) || mkdir(OTA_FW_ROOT, 0700) ||
       mount("/dev/nandp3", DATA_ROOT, "ext4", MS_RDONLY | MS_NOSUID | MS_NODEV | MS_NOEXEC, "noload"))
    {
        goto done;
    }

    data_mounted = 1;
    why = "cannot open staged update";
    data = open(DATA_ROOT, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if(data < 0 || trusted_dir(data))
    {
        goto done;
    }

    root = openat(data, "SoftwareUpdate", O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if(root < 0 || trusted_dir(root))
    {
        goto done;
    }

    dir = openat(root, "prepared", O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if(dir < 0 || trusted_dir(dir))
    {
        goto done;
    }

    why = "BootManifest does not match trusted installation digest";
    if(verify_boot_manifest(dir, pin))
    {
        goto done;
    }

    why = "firmware authentication failed";
    ui(25, "Verifying firmware...");
    if(verify_firmware(dir, pin, &dev))
    {
        goto done;
    }

    why = "System authorization or digest mismatch";
    s->fd = staged_file(dir, "System.img4", OTA_SYSTEM_BYTES + 2ULL * OTA_META_MAX, &size);
    ui(100, "Verifying System...");
    if(s->fd < 0 || system_metadata(s, size, pin, &dev) || system_stream(s, s->fd, s->offset, -1, 100, 350))
    {
        goto done;
    }

    why = "Data migration preflight failed";
    ui(350, "Checking Data...");
    if(run_migration(0))
    {
        goto done;
    }

#ifndef UPDATED_EXPERIMENTAL_SINGLE_SLOT
    /* No writes and no nonce commit in the default build. Keep request for
- inspection on failure; on success return to the original installed OS. */
    why = "preflight succeeded but cannot clear boot-test request";
    close(s->fd);
    s->fd = -1;
    close(dir);
    dir = -1;
    close(root);
    root = -1;
    close(data);
    data = -1;

    if(umount(DATA_ROOT))
    {
        goto done;
    }

    data_mounted = 0;
    if(ota_mode_transition(nv, OTA_MODE_REQUESTED, OTA_MODE_NORMAL))
    {
        goto done;
    }

    ui(1000, "Verification complete");
    fprintf(stderr, "updated: authenticated preflight passed; no System/Firmware/Data writes or nonce commit.\n");
    rc = 0;
#else
    /* Explicit VM-only opt-in. Requires eBoot to recognize state 2 and
- retain an independent recovery route. No automatic retry of state 2. */
    why = "cannot enter installation state";
    if(pending_matches(&dev) || ota_mode_transition(nv, OTA_MODE_REQUESTED, OTA_MODE_INSTALLING))
    {
        goto done;
    }

    why = "firmware staging failed";
    ui(350, "Staging firmware...");
    if(mount("/dev/nandp1", OTA_FW_ROOT, "ext4", MS_NOSUID | MS_NODEV | MS_NOEXEC, NULL))
    {
        goto done;
    }

    fw_mounted = 1;
    firmware = open(OTA_FW_ROOT, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if(firmware < 0 || trusted_dir(firmware) || stage_firmware(firmware))
    {
        goto done;
    }

    why = "System write or verification failed";
    system = open("/dev/nandp2", O_RDWR | O_EXCL | O_CLOEXEC | O_NOFOLLOW);
    if(system < 0)
    {
        goto done;
    }

    struct stat sysst;
    uint64_t capacity;
    if(fstat(system, &sysst) || !S_ISBLK(sysst.st_mode) || ioctl(system, BLKGETSIZE64, &capacity) || capacity != OTA_SYSTEM_BYTES)
    {
        goto done;
    }

    ui(400, "Installing System...");
    if(system_stream(s, s->fd, s->offset, system, 400, 700) || fsync(system) || ioctl(system, BLKFLSBUF))
    {
        goto done;
    }

    ui(700, "Verifying installed System...");
    if(system_stream(s, system, 0, -1, 700, 850))
    {
        goto done;
    }

    if(close(system))
    {
        system = -1;
        goto done;
    }

    system = -1;
    close(s->fd);
    s->fd = -1;
    close(dir);
    dir = -1;
    close(root);
    root = -1;
    close(data);
    data = -1;

    why = "Data migration failed";
    if(umount(DATA_ROOT))
    {
        goto done;
    }

    data_mounted = 0;
    if(mount("/dev/nandp3", DATA_ROOT, "ext4", MS_NOSUID | MS_NODEV | MS_NOEXEC, NULL))
    {
        goto done;
    }

    data_mounted = 1;
    ui(850, "Migrating Data...");
    if(run_migration(1) || umount(DATA_ROOT))
    {
        goto done;
    }

    data_mounted = 0;
    why = "firmware publication failed";
    ui(875, "Installing firmware...");
    if(pending_matches(&dev) || publish_firmware(firmware))
    {
        goto done;
    }

    if(close(firmware))
    {
        firmware = -1;
        goto done;
    }

    firmware = -1;
    if(umount(OTA_FW_ROOT))
    {
        goto done;
    }

    fw_mounted = 0;
    why = "BootNonce commitment failed";
    ui(975, "Finalizing update...");
    sync();
    if(pending_matches(&dev) || ioctl(auth, EMEX64_IM4M_COMMIT_NONCE, 0))
    {
        goto done;
    }

    why = "committed BootNonce but cannot clear OTA state";
    if(ota_mode_transition(nv, OTA_MODE_INSTALLING, OTA_MODE_NORMAL))
    {
        goto done;
    }

    /* The new boot chain is committed and OTA mode is normal. Cleanup is
- now best-effort: a storage error must not strand a successful update.
- Never delete the staging directory during preflight or on failure. */
    ui(990, "Cleaning up...");
    if(mount("/dev/nandp3", DATA_ROOT, "ext4", MS_NOSUID | MS_NODEV | MS_NOEXEC, NULL))
    {
        perror("updated: installation succeeded; cannot mount Data for cleanup");
    }
    else
    {
        data_mounted = 1;
        data = open(DATA_ROOT, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        if(data < 0 || cleanup_softwareupdate(data))
        {
            perror("updated: installation succeeded; SoftwareUpdate cleanup incomplete");
        }
        else
        {
            fprintf(stderr, "updated: SoftwareUpdate directory removed.\n");
        }

        if(data >= 0)
        {
            close(data);
            data = -1;
        }

        if(umount(DATA_ROOT))
        {
            perror("updated: cannot unmount Data after cleanup");
        }
        else
        {
            data_mounted = 0;
        }
    }

    ui(1000, "Update complete");
    rc = 0;
#endif

done:
    if(rc)
    {
        fprintf(stderr, "updated: %s; OTA state retained, no automatic reboot.\n", why);
        if(label_fd >= 0)
        {
            (void)write(label_fd, "Update stopped", 14);
        }
    }

    if(s && s->fd >= 0)
    {
        close(s->fd);
    }

    if(system >= 0)
    {
        close(system);
    }

    if(dir >= 0)
    {
        close(dir);
    }

    if(root >= 0)
    {
        close(root);
    }

    if(data >= 0)
    {
        close(data);
    }

    if(firmware >= 0)
    {
        close(firmware);
    }

    if(fw_mounted)
    {
        (void)umount(OTA_FW_ROOT);
    }

    if(data_mounted)
    {
        (void)umount(DATA_ROOT);
    }

    if(nv >= 0)
    {
        close(nv);
    }

    if(current >= 0)
    {
        close(current);
    }

    if(auth >= 0)
    {
        close(auth);
    }

    for(size_t i = 0; i < OTA_FW_COUNT; i++)
    {
        free(fw[i].bytes);
        fw[i].bytes = NULL;
    }

    free(s);
    return rc;
}

int main(int argc,
         char **argv)
{
    if(getpid() == 1)
    {
        /* Authenticated UpdateBrain PID 1. */
        (void)mount("devtmpfs", "/dev", "devtmpfs", MS_NOSUID, NULL);
        int console = open("/dev/console", O_RDWR | O_CLOEXEC);
        if(console >= 0)
        {
            for(int i = 0; i < 3; ++i)
            {
                (void)dup2(console, i);
            }

            if(console > 2)
            {
                close(console);
            }
        }

        (void)mount("proc", "/proc", "proc", MS_NOSUID | MS_NODEV | MS_NOEXEC, NULL);
        (void)mount("sysfs", "/sys", "sysfs", MS_NOSUID | MS_NODEV | MS_NOEXEC, NULL);
        (void)mount(NULL, "/", NULL, MS_REMOUNT | MS_RDONLY, NULL);
        ui_init();
        if(install_ota() == 0)
        {
            fflush(NULL);
            sync();
            sleep(3); /* allow the kernel's existing progress animation to settle */
            if(reboot(RB_AUTOBOOT) < 0)
            {
                perror("updated: reboot");
            }
        }

        for(;;)
        {
            pause();
        }
    }

    if(argc == 2 && !strcmp(argv[1], "--plan-data"))
    {
        return run_migration(0);
    }

    if(argc == 2 && !strcmp(argv[1], "--migrate-data"))
    {
#ifdef UPDATED_HOST_TEST
        return run_migration(1);
#else
        fprintf(stderr, "updated: Data writes are restricted to the authenticated offline installer.\n");
        return 2;
#endif
    }

    fprintf(stderr, "usage: updated --plan-data | --migrate-data\n");
    return 2;
}
