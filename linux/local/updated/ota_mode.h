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

#ifndef SHIRA_OTA_MODE_H
#define SHIRA_OTA_MODE_H

#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <unistd.h>

#define OTA_MODE_DEVICE     "/dev/ota-update"
#define OTA_MODE_NORMAL     0U
#define OTA_MODE_REQUESTED  1U
#define OTA_MODE_INSTALLING 2U

struct ota_mode_transition {
    uint32_t expected;
    uint32_t desired;
};

#define OTA_MODE_GET        _IOR('O', 0x40, uint32_t)
#define OTA_MODE_TRANSITION _IOW('O', 0x41, struct ota_mode_transition)
_Static_assert(sizeof(struct ota_mode_transition) == 8, "OTA mode ABI mismatch");

static inline int ota_mode_open(void)
{
    int fd = open(OTA_MODE_DEVICE, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if(fd < 0)
    {
        return -1;
    }

    struct stat st;
    if(fstat(fd, &st) < 0 || !S_ISCHR(st.st_mode))
    {
        close(fd);
        errno = ENODEV;
        return -1;
    }

    return fd;
}

static inline int ota_mode_get(int fd,
                               uint32_t *mode)
{
    if(ioctl(fd, OTA_MODE_GET, mode) < 0)
    {
        return -1;
    }

    if(*mode > OTA_MODE_INSTALLING)
    {
        errno = EINVAL;
        return -1;
    }

    return 0;
}

static inline int ota_mode_transition(int fd,
                                      uint32_t from,
                                      uint32_t to)
{
    struct ota_mode_transition t = { from, to };
    uint32_t actual;

    if(ioctl(fd, OTA_MODE_TRANSITION, &t) < 0)
    {
        return -1;
    }

    if(ota_mode_get(fd, &actual) < 0)
    {
        return -1;
    }

    if(actual != to)
    {
        errno = EIO;
        return -1;
    }

    return 0;
}

#endif /* SHIRA_OTA_MODE_H */
