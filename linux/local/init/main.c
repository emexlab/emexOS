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
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>
#include <errno.h>
#include <mntent.h>
#include <stdarg.h>
#include <stdbool.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>

#define DATA_MOUNT_PATH         "/private/data"
#define FIRMLINKS_PATH          "/usr/share/firmlinks"
#define REGISTER_PATH           "/sys/fs/firmlinks/register"
#define REGISTER_MAX            4096

/*
 * the only process which can register new
 * firmlinks is the init process so this is
 * a safe compatibility switch fro now.
 *
 * the reason bind mounts are currently used is
 * simple, it is because kernel level firmlink
 * support currently breaks rebooting linux.
 *
 * It also adds many more issues across namespaces.
 */
#ifndef DO_FIRMLINK_EMULATION
#define DO_FIRMLINK_EMULATION   1
#endif

__attribute__((noreturn, format(printf, 1, 2)))
static void fatal(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
    exit(EXIT_FAILURE);
}

static bool is_dir(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

static bool is_mounted(const char *target)
{
    FILE *fp = setmntent("/proc/mounts", "re");
    if(!fp)
    {
        return false;
    }

    struct mntent *ent;
    bool found = false;
    while((ent = getmntent(fp)) != NULL)
    {
        if(strcmp(ent->mnt_dir, target) == 0)
        {
            found = true;
            break;
        }
    }

    endmntent(fp);
    return found;
}

void apply_firmlinks(void)
{
    FILE *fp = fopen(FIRMLINKS_PATH, "re");
    if(!fp)
    {
        fatal("Failed to open " FIRMLINKS_PATH ": %s", strerror(errno));
    }

    char line[PATH_MAX * 2];
    size_t line_no = 0;

    while(fgets(line, sizeof(line), fp) != NULL)
    {
        line_no++;

        size_t len = strlen(line);
        if(len == sizeof(line) - 1 && line[len - 1] != '\n')
        {
            fclose(fp);
            fatal("Firmlinks line %zu too long", line_no);
        }

        char *p = line;
        while(*p && isspace((unsigned char)*p))
        {
            p++;
        }
        if(*p == '\0' || *p == '#')
        {
            continue;
        }

        char *source = p;
        while(*p && !isspace((unsigned char)*p))
        {
            p++;
        }
        if(*p != '\0')
        {
            *p++ = '\0';
        }

        while(*p && isspace((unsigned char)*p))
        {
            p++;
        }
        char *target = p;
        while(*p && !isspace((unsigned char)*p))
        {
            p++;
        }
        if (*p != '\0') {
            *p++ = '\0';
        }

        while(*p && isspace((unsigned char)*p))
        {
            p++;
        }
        if(*target == '\0' || *p != '\0')
        {
            fclose(fp);
            fatal("Malformed firmlink entry at line %zu", line_no);
        }

        if(!is_dir(source))
        {
            fclose(fp);
            fatal("Missing System directory: %s", source);
        }

        char full_target[PATH_MAX];
        int n = snprintf(full_target, sizeof(full_target), DATA_MOUNT_PATH "/%s", target);
        if(n < 0 || (size_t)n >= sizeof(full_target))
        {
            fclose(fp);
            fatal("Target path too long: " DATA_MOUNT_PATH "/%s", target);
        }

        if(!is_dir(full_target))
        {
            fclose(fp);
            fatal("Missing Data directory: %s", full_target);
        }

#if DO_FIRMLINK_EMULATION
        if(mount(full_target, source, NULL, MS_BIND, NULL) < 0)
        {
            int err = errno;
            fclose(fp);
            fatal("Failed to bind mount %s -> %s: %s", full_target, source, strerror(err));
        }
#endif /* DO_FIRMLINK_EMULATION */
    }

    if(ferror(fp))
    {
        int err = errno;
        fclose(fp);
        fatal("Failed reading " FIRMLINKS_PATH ": %s", strerror(err));
    }

    fclose(fp);
}

#if !DO_FIRMLINK_EMULATION
void register_firmlinks(void)
{
    char buf[REGISTER_MAX];
    int hdr = snprintf(buf, sizeof(buf), "%s\n", DATA_MOUNT_PATH);
    if(hdr < 0 || (size_t)hdr >= sizeof(buf))
    {
        fatal("Firmlink registration failed: data path too long");
    }

    size_t total = (size_t)hdr;
    int src_fd = open(FIRMLINKS_PATH, O_RDONLY | O_CLOEXEC);
    if(src_fd < 0)
    {
        fatal("Firmlink registration failed: open " FIRMLINKS_PATH ": %s", strerror(errno));
    }

    while(total < sizeof(buf))
    {
        ssize_t r = read(src_fd, buf + total, sizeof(buf) - total);
        if(r < 0)
        {
            if(errno == EINTR)
            {
                continue;
            }
            int err = errno;
            close(src_fd);
            fatal("Firmlink registration failed: read " FIRMLINKS_PATH ": %s", strerror(err));
        }

        if(r == 0)
        {
            break;
        }
        total += (size_t)r;
    }

    if(total == sizeof(buf))
    {
        char extra;
        ssize_t r;
        do
        {
            r = read(src_fd, &extra, 1);
        } while(r < 0 && errno == EINTR);

        if(r > 0)
        {
            close(src_fd);
            fatal("Firmlink registration failed: payload exceeds %d bytes", REGISTER_MAX);
        }

        if(r < 0)
        {
            int err = errno;
            close(src_fd);
            fatal("Firmlink registration failed: read " FIRMLINKS_PATH ": %s", strerror(err));
        }
    }

    close(src_fd);

    int reg_fd = open(REGISTER_PATH, O_WRONLY | O_CLOEXEC);
    if(reg_fd < 0)
    {
        fatal("Firmlink registration failed: open " REGISTER_PATH ": %s", strerror(errno));
    }

    /* Single write(2) syscall matching dd bs=4096 count=1 */
    ssize_t written;
    do {
        written = write(reg_fd, buf, total);
    } while (written < 0 && errno == EINTR);

    int write_err = errno;
    close(reg_fd);

    if(written < 0)
    {
        fatal("Firmlink registration failed: %s", strerror(write_err));
    }
    if((size_t)written != total)
    {
        fatal("Firmlink registration failed: short write (%zd/%zu bytes)", written, total);
    }
}
#endif /* !DO_FIRMLINK_EMULATION */

int main(int, char **argv, char **envp)
{
    /* mounting at mount points early */
    if(mount("proc", "/proc", "proc", 0, NULL) < 0)
    {
        fatal("mounting procfs failed");
        return -1;
    }

    if(mount("sysfs", "/sys", "sysfs", 0, NULL) < 0)
    {
        fatal("mounting sysfs failed");
        return -1;
    }

    /* mounting data */
    if(!is_mounted(DATA_MOUNT_PATH))
    {
        if(mount("/dev/nandp3", DATA_MOUNT_PATH, "ext4", MS_NOSUID | MS_NODEV, NULL) < 0)
        {
            fatal("Failed to mount Data: %s", strerror(errno));
        }
    }

    /* verifying & registering firmlinks */
    apply_firmlinks();
#if !DO_FIRMLINK_EMULATION
    register_firmlinks();
#endif /* !DO_FIRMLINK_EMULATION */

    /* handoff control to systemd */
    execve("/usr/lib/systemd/systemd", argv, envp);
}
