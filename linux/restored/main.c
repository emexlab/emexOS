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
#include <errno.h>
#include <endian.h>
#include <pthread.h>
#include <stdatomic.h>
#include <linux/usb/functionfs.h>
#include <fcntl.h>
#include <inttypes.h>
#include <linux/fs.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <time.h>
#include "restore_img4.h"
#include <openssl/evp.h>
#include <openssl/crypto.h>
#include <sys/reboot.h>

#define FW_LIMIT            (32u * 1024u * 1024u)
#define FW_TOTAL_LIMIT      (48u * 1024u * 1024u)
#define USB_TRANSFER_SIZE   (1024u * 1024u)
#define SYSTEM_BUFFER_SIZE  (8u * 1024u * 1024u)
#define VERIFY_BUFFER_SIZE  (1u * 1024u * 1024u)
#define SYSTEM_BYTES        UINT64_C(2147483648)
#define FFS                 "/run/restore-usb"
#define UDC                 "/sys/kernel/config/usb_gadget/shira/UDC"
#define UDC_NAME            "emex64-udc"
#define INTERFACE_NAME      "Shira Restore"

static struct fw_payload {
    const char *name;
    const char *type;
    const char *path;
    uint8_t *data;
    size_t size;
} firmware[] = {
    {"LLB", "illb", "llb.img4.pending", NULL, 0},
    {"eBoot", "ebot", "eboot.img4", NULL, 0},
    {"BootLogo", "logo", "emexlogo.img4", NULL, 0},
    {"KernelCache", "krnl", "kernelcache.img4", NULL, 0},
};

#define FW_COUNT (sizeof(firmware) / sizeof(firmware[0]))

struct speed_desc {
    struct usb_interface_descriptor interface;
    struct usb_endpoint_descriptor_no_audio out, in;
} __attribute__((packed));

struct descriptors {
    struct usb_functionfs_descs_head_v2 head;
    __le32 fs_count, hs_count;
    struct speed_desc fs, hs;
} __attribute__((packed));

struct strings {
    struct usb_functionfs_strings_head head;
    __le16 lang;
    char name[sizeof(INTERFACE_NAME)];
} __attribute__((packed));

static atomic_uint ui_target, ui_displayed;
static atomic_bool ui_frozen;
static int ui_fd = -1;

static void ui_sleep(unsigned ms)
{
    struct timespec t = { .tv_sec = ms / 1000, .tv_nsec = (long)(ms % 1000) * 1000000L };
    while(nanosleep(&t, &t) && errno == EINTR) {}
}

static void ui_progress(unsigned value)
{
    unsigned prev = atomic_load(&ui_target);
    while(value > prev && !atomic_compare_exchange_weak(&ui_target, &prev, value)) {}
}

static void ui_freeze(void)
{
    atomic_store(&ui_frozen, 1);
}

static int ui_draw(unsigned value)
{
    uint32_t v = value;
    ssize_t n;
    do
    {
        n = write(ui_fd, &v, sizeof(v));
    } while (n < 0 && errno == EINTR);
    if(n != sizeof(v))
    {
        return -1;
    }
    atomic_store(&ui_displayed, value);
    return 0;
}

static void *ui_thread(void*)
{
    unsigned shown = 0;
    for(;;)
    {
        unsigned target = atomic_load(&ui_target);
        if(atomic_load(&ui_frozen) || target <= shown)
        {
            ui_sleep(40);
            continue;
        }

        unsigned gap = target - shown;
        unsigned step = gap > 30 ? (gap + 2) / 3 : (gap > 5 ? 5 : gap);
        unsigned start = shown;
        for(unsigned frame = 1; frame <= 10; ++frame)
        {
            if(atomic_load(&ui_frozen))
            {
                break;
            }
            unsigned ease = frame * frame * (30 - 2 * frame);
            unsigned next = start + (step * ease) / 1000;
            if(next != shown)
            {
                if(ui_draw(next))
                {
                    ui_freeze();
                    return NULL;
                }
                shown = next;
            }
            ui_sleep(16);
        }
        ui_sleep(65);
    }
    return NULL;
}

static void ui_start(void)
{
    pthread_t thread;
    ui_fd = open("/dev/restore-progress", O_WRONLY | O_CLOEXEC | O_NOFOLLOW);
    if(ui_fd < 0)
    {
        return;
    }

    if(ui_draw(0) || pthread_create(&thread, NULL, ui_thread, NULL))
    {
        close(ui_fd); ui_fd = -1;
        return;
    }

    pthread_detach(thread);
}

static void ui_finish_hold(void)
{
    if(ui_fd < 0 || atomic_load(&ui_frozen))
    {
        return;
    }
    for(unsigned i = 0; i < 250 && atomic_load(&ui_displayed) < 1000 && !atomic_load(&ui_frozen); ++i)
    {
        ui_sleep(20);
    }
    if(atomic_load(&ui_displayed) == 1000)
    {
        ui_sleep(700);
    }
}

#define NAND "/dev/nand"

static enum {
    IDLE,
    AUTHORIZED,
    PARTITIONED,
    FORMATTED,
    MOUNTED,
    FIRMWARE_STAGED,
    SYSTEM_VERIFIED,
    COMPLETE,
    FAILED
} state;

static const char *states[] = {
    "Idle",
    "Authorized",
    "Partitioned",
    "Formatted",
    "Mounted",
    "FirmwareStaged",
    "SystemVerified",
    "Complete",
    "Failed"
};

static int usb_in = -1;
static int usb_out = -1;
static atomic_uint generation;
static atomic_bool enabled;
static int reply_failed;
static unsigned int session;

static void reply(const char *kind,
                  const char *msg)
{
    if(usb_in < 0)
    {
        printf("%s %s\n", kind, msg);
        fflush(stdout);
        return;
    }

    if(reply_failed || !atomic_load(&enabled) || session != atomic_load(&generation))
    {
        reply_failed = 1;
        return;
    }

    char buf[512];
    int len = snprintf(buf, sizeof(buf), "%s %s\n", kind, msg);
    if(len < 0 || (size_t)len >= sizeof(buf))
    {
        reply_failed = 1;
        return;
    }
    ssize_t n;
    do
    {
        n = write(usb_in, buf, (size_t)len);
    } while(n < 0 && errno == EINTR);
    if(n != len)
    {
        reply_failed = 1;
    }
}

static int capacity(uint64_t *size)
{
    int fd = open(NAND, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if(fd < 0)
    {
        return -1;
    }

    struct stat st;
    int rc = fstat(fd, &st);
    if(!rc && !S_ISBLK(st.st_mode))
    {
        errno = ENOTBLK; rc = -1;
    }
    if(!rc)
    {
        rc = ioctl(fd, BLKGETSIZE64, size);
    }

    int saved = errno;
    close(fd); errno = saved;
    return rc;
}

static int run(char *const argv[],
               const char *input)
{
    int fd = -1;
    if(input)
    {
        char path[] = "/run/restored-input.XXXXXX";
        fd = mkstemp(path);
        if(fd < 0)
        {
            return -1;
        }
        unlink(path);
        size_t len = strlen(input), off = 0;
        while(off < len)
        {
            ssize_t n = write(fd, input + off, len - off);
            if(n < 0 && errno == EINTR)
            {
                continue;
            }
            if(n <= 0)
            {
                close(fd);
                return -1;
            }
            off += (size_t)n;
        }
        if(lseek(fd, 0, SEEK_SET) < 0)
        {
            close(fd);
            return -1;
        }
    }
    else
    {
        fd = open("/dev/null", O_RDONLY);
    }

    if(fd < 0)
    {
        return -1;
    }

    pid_t pid = fork();
    if(pid == 0)
    {
        if(dup2(fd, STDIN_FILENO) < 0 || dup2(STDERR_FILENO, STDOUT_FILENO) < 0)
        {
            _exit(126);
        }
        if(fd != STDIN_FILENO)
        {
            close(fd);
        }
        execv(argv[0], argv);
        _exit(127);
    }

    close(fd);
    if(pid < 0)
    {
        return -1;
    }

    int status;
    while(waitpid(pid, &status, 0) < 0)
    {
        if(errno != EINTR)
        {
            return -1;
        }
    }
    return WIFEXITED(status) && WEXITSTATUS(status) == 0 ? 0 : -1;
}

static int partitions_ready(void)
{
    const char *paths[] = {
        NAND "p1",
        NAND "p2",
        NAND "p3"
    };

    for(int i = 0; i < 10; ++i)
    {
        int ready = 1;
        for(size_t j = 0; j < 3; ++j)
        {
            struct stat st;
            if(lstat(paths[j], &st) || !S_ISBLK(st.st_mode)) ready = 0;
        }
        if(ready)
        {
            return 0;
        }
        sleep(1);
    }
    return -1;
}

static void fail(const char *msg)
{
    state = FAILED;
    ui_freeze();
    reply("Error", msg);
}

static uint8_t current_pin[64], install_pin[64];
static struct emex64_img4_device trusted_device;
static int trusted;
static int read_pin(const char *path,
                    uint8_t pin[64],
                    struct emex64_img4_device *device)
{
    int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    struct stat st;
    size_t off = 0;
    uint8_t tail;
    ssize_t n;

    if(fd < 0)
    {
        return -1;
    }
    if(fstat(fd, &st) || !S_ISCHR(st.st_mode))
    {
        goto bad_apple;
    }

    while(off < 64)
    {
        n = read(fd, pin + off, 64 - off);
        if(n < 0 && errno == EINTR)
        {
            continue;
        }
        if(n <= 0)
        {
            goto bad_apple;
        }
        off += (size_t)n;
    }

    do
    {
        n = read(fd, &tail, 1);
    } while(n < 0 && errno == EINTR);

    if(n != 0 || !memcmp(pin, (uint8_t[64]){0}, 64))
    {
        goto bad_apple;
    }
    if(device && ioctl(fd, EMEX64_IM4M_GET_DEVICE, device))
    {
        goto bad_apple;
    }
    close(fd);
    return 0;
bad_apple:
    close(fd);
    return -1;
}

static int load_trust(void)
{
    if(trusted)
    {
        return 0;
    }

    if(read_pin("/dev/im4m", current_pin, NULL) ||
       read_pin("/dev/install-im4m", install_pin, &trusted_device) ||
       !trusted_device.ecid ||
       !memcmp(current_pin, install_pin, 64))
    {
        return -1;
    }

    trusted = 1;
    return 0;
}

static void free_firmware(void)
{
    for(size_t i = 0; i < FW_COUNT; ++i)
    {
        free(firmware[i].data);
        firmware[i].data = NULL;
        firmware[i].size = 0;
    }
}

static int firmware_ready(void)
{
    for(size_t i = 0; i < FW_COUNT; ++i)
    {
        if(!firmware[i].data)
        {
            return 0;
        }
    }
    return 1;
}

static void manifest_digests(void)
{
    static const char hex[] = "0123456789ABCDEF";
    char a[129], b[129], msg[300];
    if(load_trust())
    {
        reply("Error", "No authenticated install manifest");
        return;
    }
    for(size_t i = 0; i < 64; ++i)
    {
        a[i * 2] = hex[current_pin[i] >> 4];
        a[i * 2 + 1] = hex[current_pin[i] & 15];
        b[i * 2] = hex[install_pin[i] >> 4];
        b[i * 2 + 1] = hex[install_pin[i] & 15];
    }
    a[128] = b[128] = 0;
    snprintf(msg, sizeof(msg), "Restore=%s Install=%s", a, b);
    reply("OK", msg);
}

static void receive_firmware(const char *cmd)
{
    char name[32], extra;
    uint64_t size;
    size_t total = 0, off = 0;
    struct fw_payload *slot = NULL;

    if(state != IDLE || usb_out < 0 || load_trust())
    {
        reply("Error", "Firmware upload requires idle USB session and authenticated install manifest"); return;
    }

    if(sscanf(cmd, "SendPayload %31s %" SCNu64 " %c", name, &size, &extra) != 2 || !size || size > FW_LIMIT)
    {
        reply("Error", "Invalid firmware upload size"); return;
    }

    for(size_t i = 0; i < FW_COUNT; ++i)
    {
        if(!strcmp(firmware[i].name, name))
        {
            slot = &firmware[i];
        }
        total += firmware[i].size;
    }

    if(!slot || slot->data || size > FW_TOTAL_LIMIT - total)
    {
        reply("Error", "Unknown, duplicate or oversized firmware component");
        return;
    }

    uint8_t *data = malloc((size_t)size);
    if(!data)
    {
        reply("Error", "Firmware allocation failed");
        return;
    }

    reply("OK", "Ready");
    while(off < size && !reply_failed && atomic_load(&enabled) && session == atomic_load(&generation))
    {
        size_t count = (size_t)size - off;
        if(count > 32768)
        {
            count = 32768;
        }
        ssize_t n = read(usb_out, data + off, count);
        if(n < 0 && errno == EINTR)
        {
            continue;
        }
        if(n <= 0)
        {
            break;
        }
        off += (size_t)n;
    }

    if(off != size || reply_failed || !atomic_load(&enabled) || session != atomic_load(&generation))
    {
        free(data);
        free_firmware();
        reply("Error", "Firmware transfer interrupted");
        return;
    }

    if(restore_img4_verify(data, (size_t)size, slot->type, install_pin, &trusted_device))
    {
        free(data);
        free_firmware();
        reply("Error", "IMG4 authorization or payload digest mismatch");
        return;
    }

    slot->data = data; slot->size = (size_t)size;
    unsigned verified = 0;
    for(size_t i = 0; i < FW_COUNT; ++i)
    {
        if(firmware[i].data)
        {
            ++verified;
        }
    }

    ui_progress(50 * verified / FW_COUNT);
    char message[64];
    snprintf(message, sizeof(message), "Verified %s", slot->name);
    reply("OK", message);
}

static int write_all(int fd,
                     const uint8_t *data,
                     size_t size)
{
    while(size)
    {
        ssize_t n = write(fd, data, size);
        if(n < 0 && errno == EINTR)
        {
            continue;
        }
        if(n <= 0)
        {
            return -1;
        }
        data += n; size -= (size_t)n;
    }
    return 0;
}

static void install_firmware(void)
{
    int dir, fd, failed = 0;
    struct stat st;
    if(state != MOUNTED || !firmware_ready() || load_trust())
    {
        reply("Error", "Verified firmware and mounted partition required");
        return;
    }

    /*
     * the LLB is deliberately not published until the
     * System image is verified for obvious reasons.
     */
    dir = open("/mnt", O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if(dir < 0)
    {
        fail("Firmware directory unavailable");
        umount("/mnt");
        return;
    }

    if(!fstatat(dir, "llb.img4", &st, AT_SYMLINK_NOFOLLOW) || errno != ENOENT)
    {
        close(dir);
        fail("Unexpected bootable LLB on firmware partition");
        umount("/mnt");
        return;
    }

    for(size_t i = 0; i < FW_COUNT; ++i)
    {
        struct fw_payload *p = &firmware[i];
        char msg[64];
        snprintf(msg, sizeof(msg), "Installing %s", p->name);
        reply("Log", msg);
        if(reply_failed || !atomic_load(&enabled) || session != atomic_load(&generation))
        {
            failed = 1;
            break;
        }

        /* reverify the exact bytes that are written */
        if(restore_img4_verify(p->data, p->size, p->type, install_pin, &trusted_device))
        {
            failed = 1;
            break;
        }

        fd = openat(dir, p->path, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0644);
        if(fd < 0)
        {
            failed = 1;
            break;
        }
        int rc = write_all(fd, p->data, p->size);
        if(!rc)
        {
            rc = fsync(fd);
        }
        if(close(fd))
        {
            rc = -1;
        }
        if(rc)
        {
            unlinkat(dir, p->path, 0); failed = 1;
            break;
        }
        ui_progress(100 + 45 * (i + 1) / FW_COUNT);
    }
    if(fsync(dir) || syncfs(dir))
    {
        failed = 1;
    }
    if(close(dir))
    {
        failed = 1;
    }
    if(umount("/mnt"))
    {
        failed = 1;
    }
    free_firmware();
    if(failed)
    {
        fail("Firmware staging failed");
        return;
    }
    state = FIRMWARE_STAGED; ui_progress(150);
    reply("OK", states[state]);
}

static int active_session(void)
{
    return !reply_failed && atomic_load(&enabled) && session == atomic_load(&generation);
}

static int usb_read_all(uint8_t *p,
                        size_t n)
{
    while(n && active_session())
    {
        size_t count = n > USB_TRANSFER_SIZE ? USB_TRANSFER_SIZE : n;
        ssize_t got = read(usb_out, p, count);
        if(got < 0 && errno == EINTR)
        {
            continue;
        }
        if(got <= 0)
        {
            return -1;
        }
        p += got; n -= (size_t)got;
    }

    return n || !active_session() ? -1 : 0;
}

static void receive_system(const char *cmd)
{
    unsigned pn, tn;
    char extra;
    uint64_t raw, bytes = 0;
    uint8_t expected[64], actual[64];
    size_t start;
    uint8_t *prefix = NULL, *tail = NULL, *buf = NULL;
    EVP_MD_CTX *ctx = NULL;
    int fd = -1, ok = 0;
    struct stat st;
    const char *why = "System metadata rejected";

    if(state != FIRMWARE_STAGED || usb_out < 0 || load_trust())
    {
        reply("Error", "Verified staged firmware required"); return;
    }

    if(sscanf(cmd, "SendSystem %u %u %" SCNu64 " %c", &pn, &tn, &raw, &extra) != 3 || !pn || pn > 65536 || !tn || tn > 65536 || !raw || raw > SYSTEM_BYTES || raw % 4096 != 0)
    {
        reply("Error", "Invalid System dimensions");
        return;
    }

    prefix = malloc(pn);
    tail = malloc(tn);
    buf = malloc(SYSTEM_BUFFER_SIZE);
    ctx = EVP_MD_CTX_new();
    if(!prefix || !tail || !buf || !ctx)
    {
        goto out;
    }

    reply("OK", "ReadyMetadata");
    if(usb_read_all(prefix, pn) || usb_read_all(tail, tn) || restore_system_metadata(prefix, pn, tail, tn, raw, install_pin, &trusted_device, &start, expected))
    {
        goto out;
    }

    why = "System partition unavailable or wrong size";
    fd = open(NAND "p2", O_RDWR | O_EXCL | O_CLOEXEC | O_NOFOLLOW);
    if(fd < 0 || fstat(fd, &st) || !S_ISBLK(st.st_mode) || ioctl(fd, BLKGETSIZE64, &bytes) || bytes < raw)
    {
        goto out;
    }

    reply("OK", "ReadyFilesystem");
    why = "Filesystem transfer or write failed";
    for(uint64_t off = 0; off < raw;)
    {
        size_t count = raw - off > SYSTEM_BUFFER_SIZE ? SYSTEM_BUFFER_SIZE : (size_t)(raw - off);
        if(usb_read_all(buf, count) || write_all(fd, buf, count))
        {
            goto out;
        }
        off += count;
        ui_progress(150 + (unsigned)(590 * off / raw));
    }

    why = "Filesystem flush failed";
    reply("Log", "Flushing filesystem");
    if(fsync(fd))
    {
        goto out;
    }

    reply("Log", "Filesystem synced");
    if(ioctl(fd, BLKFLSBUF))
    {
        goto out;
    }

    reply("Log", "Filesystem cache flushed");
    if(lseek(fd, 0, SEEK_SET) != 0)
    {
        goto out;
    }

    ui_progress(750);
    reply("Log", "Verifying filesystem");
    why = "Filesystem verification failed";
    if(EVP_DigestInit_ex(ctx, EVP_shake256(), NULL) != 1 || EVP_DigestUpdate(ctx, prefix + start, pn - start) != 1)
    {
        goto out;
    }

    for(uint64_t off = 0; off < raw;)
    {
        size_t count = raw - off > VERIFY_BUFFER_SIZE ? VERIFY_BUFFER_SIZE : (size_t)(raw - off);
        size_t got = 0;
        while(got < count)
        {
            ssize_t n = read(fd, buf + got, count - got);
            if(n < 0 && errno == EINTR)
            {
                continue;
            }
            if(n <= 0)
            {
                goto out;
            }
            got += (size_t)n;
        }
        if(!active_session() || EVP_DigestUpdate(ctx, buf, got) != 1)
        {
            goto out;
        }
        off += got;
        ui_progress(750 + (unsigned)(190 * off / raw));
        if(off < raw)
        {
            char progress[80];
            snprintf(progress, sizeof(progress), "VerifySystem %" PRIu64 " %" PRIu64, off, raw);
            reply("Progress", progress);
        }
    }

    if(EVP_DigestFinalXOF(ctx, actual, 64) != 1 || CRYPTO_memcmp(actual, expected, 64) || !active_session())
    {
        goto out;
    }

    if(close(fd))
    {
        fd = -1;
        goto out;
    }

    fd = -1;
    ok = 1;
out:
    if(fd >= 0)
    {
        close(fd);
    }

    EVP_MD_CTX_free(ctx);
    free(prefix);
    free(tail);
    free(buf);
    if(!ok)
    {
        fail(why);
        return;
    }

    state = SYSTEM_VERIFIED;
    ui_progress(950);
    char msg[128];
    snprintf(msg, sizeof(msg), "VerifySystem %" PRIu64 " %" PRIu64, raw, raw);
    reply("Progress", msg);
    reply("OK", "SystemVerified");
}

static int initialize_data(void)
{
    int rc = -1;

    if(mkdir("/run/System", 0755) && errno != EEXIST)
    {
        return -1;
    }

    if(mkdir("/run/Data", 0755) && errno != EEXIST)
    {
        return -1;
    }

    if(mount(NAND "p2", "/run/System", "ext4", MS_RDONLY | MS_NOSUID | MS_NODEV | MS_NOEXEC, "noload"))
    {
        return -1;
    }

    if(mount(NAND "p3", "/run/Data", "ext4", MS_NOSUID | MS_NODEV | MS_NOEXEC, NULL))
    {
        umount("/run/System");
        return -1;
    }

    char *const args[] = {
        "/bin/sh",
        "-ec",
        "while read -r source target; do\n"
        "    case \"$source\" in\n"
        "        ''|\\#*) continue ;;\n"
        "    esac\n"
        "    mkdir -p \"/run/Data/$target\"\n"
        "    cp -aT \"/run/System$source\" "
        "\"/run/Data/$target\"\n"
        "done < /run/System/usr/share/firmlinks\n"
        "mkdir -p /run/Data/etc\n"
        "cp -aT /staged/etc /run/Data/etc\n"
        "chown -Rh 0:0 /run/Data/etc\n",
        NULL
    };

    rc = run(args, NULL);
    if(!rc)
    {
        int fd = open("/run/Data", O_RDONLY | O_DIRECTORY);
        if(fd < 0)
        {
            rc = -1;
        }
        else
        {
            rc = syncfs(fd);
            close(fd);
        }
    }

    if(umount("/run/Data"))
    {
        rc = -1;
    }

    if(umount("/run/System"))
    {
        rc = -1;
    }

    return rc;
}

static int commit_boot_nonce(void)
{
    int fd = open("/dev/install-im4m", O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if(fd < 0)
    {
        return -1;
    }

    int rc = ioctl(fd, EMEX64_IM4M_COMMIT_NONCE, 0);
    close(fd);
    return rc;
}

static void finish_restore(void)
{
    int dir = -1, published = 0, ok = 0;
    struct stat st;
    if(state != SYSTEM_VERIFIED || !active_session())
    {
        reply("Error", "Verified System required");
        return;
    }

    reply("Log", "Initializing Data volume");

    if(initialize_data())
    {
        fail("Data initialization failed");
        return;
    }

    if(mount(NAND "p1", "/mnt", "ext4", MS_NOEXEC | MS_NOSUID | MS_NODEV, NULL))
    {
        fail("Firmware mount failed");
        return;
    }

    dir = open("/mnt", O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if(dir < 0)
    {
        goto out;
    }

    if(!fstatat(dir, "llb.img4", &st, AT_SYMLINK_NOFOLLOW) || errno != ENOENT)
    {
        goto out;
    }

    if(!active_session() || renameat(dir, "llb.img4.pending", dir, "llb.img4"))
    {
        goto out;
    }
    published = 1;

    if(fsync(dir) || syncfs(dir))
    {
        goto out;
    }
    ok = 1;

out:
    if(!ok && published)
    {
        unlinkat(dir, "llb.img4", 0);
        fsync(dir);
        syncfs(dir);
    }

    if(dir >= 0)
    {
        close(dir);
    }

    if(umount("/mnt"))
    {
        fail("Final firmware unmount failed; inspect NAND before reboot");
        return;
    }

    if(!ok)
    {
        fail("Final boot commit failed");
        return;
    }

    reply("Log", "Committing BootNonce");
    if(!active_session() || commit_boot_nonce())
    {
        fail("BootNonce commit failed");
        return;
    }

    state = COMPLETE;
    ui_progress(1000);
    reply("OK", "Complete");
}

static void reset_session(void)
{
    free_firmware();
    if(state == AUTHORIZED)
    {
        state = IDLE;
    }

    else if(state == MOUNTED)
    {
        sync();
        umount("/mnt");
        state = FAILED;
    }

    else if(state == PARTITIONED || state == FORMATTED || state == FIRMWARE_STAGED || state == SYSTEM_VERIFIED)
    {
        state = FAILED;
    }

    if(state == FAILED)
    {
        ui_freeze();
    }
}

static void command(const char *cmd)
{
    if(!strcmp(cmd, "GetDeviceInfo"))
    {
        uint64_t size;
        if(capacity(&size))
        {
            reply("Error", "NAND unavailable");
            return;
        }
        char info[128];
        snprintf(info, sizeof(info), "Protocol=2 NANDBytes=%" PRIu64, size);
        reply("OK", info);
    }
    else if(!strcmp(cmd, "GetManifestDigests"))
    {
        manifest_digests();
    }
    else if(!strncmp(cmd, "SendPayload ", 12))
    {
        receive_firmware(cmd);
    }
    else if(!strcmp(cmd, "InstallFirmware"))
    {
        install_firmware();
    }
    else if(!strncmp(cmd, "SendSystem ", 11))
    {
        receive_system(cmd);
    }
    else if(!strcmp(cmd, "FinishRestore"))
    {
        finish_restore();
    }
    else if(!strcmp(cmd, "Reboot"))
    {
        if(state != COMPLETE || !active_session())
        {
            reply("Error", "Restore not complete");
            return;
        }
        ui_finish_hold();
        reply("OK", "Rebooting");
        if(!reply_failed)
        {
            sync();
            if(reboot(RB_AUTOBOOT))
            {
                perror("reboot");
            }
        }
    }
    else if(!strcmp(cmd, "GetStatus"))
    {
        reply("OK", states[state]);
    }
    else if(!strcmp(cmd, "StartRestore ERASE"))
    {
        uint64_t size;
        if(state != IDLE)
        {
            reply("Error", "Invalid state");
            return;
        }
        if(load_trust() || !firmware_ready())
        {
            reply("Error", "All firmware must be authorized before erase");
            return;
        }
        if(capacity(&size) || size < UINT64_C(2306867200))
        {
            reply("Error", "NAND missing or too small");
            return;
        }
    
        state = AUTHORIZED;
        ui_progress(50);
        reply("OK", states[state]);
    }
    else if(!strcmp(cmd, "PartitionNAND"))
    {
        if(state != AUTHORIZED)
        {
            reply("Error", "Erase authorization required");
            return;
        }
        reply("Log", "Partitioning NAND");
        if(reply_failed)
        {
            return;
        }
        char *const args[] = {"/usr/bin/sfdisk", "--quiet", "--wipe", "always", "--wipe-partitions", "always", NAND, NULL};
        if(run(args, "label: gpt\nsize=64MiB, name=\"Firmware\"\nsize=2GiB, name=\"System\"\nname=\"Data\"\n") || partitions_ready())
        {
            fail("Partitioning failed");
            return;
        }
        state = PARTITIONED; ui_progress(75); reply("OK", states[state]);
    }
    else if (!strcmp(cmd, "FormatNAND"))
    {
        if(state != PARTITIONED)
        {
            reply("Error", "Invalid state");
            return;
        }
        reply("Log", "Formatting Firmware and Data");
        if(reply_failed)
        {
            return;
        }

        /* ext4 cuz modern lmao */
        char *const fw[] = { "/usr/bin/mkfs.ext4", "-q", "-F", "-b", "4096", "-I", "256", "-m", "0", "-O", "none,extent,filetype,64bit,sparse_super,large_file", "-L", "Firmware", NAND "p1", NULL };
        char *const data[] = { "/usr/bin/mkfs.ext4", "-q", "-L", "Data", NAND "p3", NULL };
        if(run(fw, NULL) || run(data, NULL))
        {
            fail("Formatting failed");
            return;
        }
        state = FORMATTED;
        ui_progress(100);
        reply("OK", states[state]);
    } 
    else if(!strcmp(cmd, "MountFirmware"))
    {
        if(state != FORMATTED)
        {
            reply("Error", "Invalid state");
            return;
        }
        if(mount(NAND "p1", "/mnt", "ext4", MS_NOEXEC | MS_NOSUID | MS_NODEV, NULL))
        {
            fail("Firmware mount failed");
            return;
        }
        state = MOUNTED;
        reply("OK", states[state]);
    }
    else
    {
        reply("Error", "Unknown command");
    }
}

static struct speed_desc speed(unsigned int maxpacket)
{
    struct speed_desc d = {
        .interface = {
            .bLength = USB_DT_INTERFACE_SIZE,
            .bDescriptorType = USB_DT_INTERFACE,
            .bNumEndpoints = 2,
            .bInterfaceClass = USB_CLASS_VENDOR_SPEC,
            .bInterfaceSubClass = 0x52,
            .bInterfaceProtocol = 1,
            .iInterface = 1,
        },
        .out = {
            .bLength = USB_DT_ENDPOINT_SIZE,
            .bDescriptorType = USB_DT_ENDPOINT,
            .bEndpointAddress = 0x01,
            .bmAttributes = USB_ENDPOINT_XFER_BULK,
            .wMaxPacketSize = htole16(maxpacket),
        },
        .in = {
            .bLength = USB_DT_ENDPOINT_SIZE,
            .bDescriptorType = USB_DT_ENDPOINT,
            .bEndpointAddress = 0x82,
            .bmAttributes = USB_ENDPOINT_XFER_BULK,
            .wMaxPacketSize = htole16(maxpacket),
        },
    };
    return d;
}

static int write_record(int fd,
                        const void *buf,
                        size_t len)
{
    ssize_t n;
    do
    {
        n = write(fd, buf, len);
    } while(n < 0 && errno == EINTR);
    if(n < 0)
    {
        return -1;
    }
    if((size_t)n != len)
    {
        errno = EIO; return -1;
    }
    return 0;
}

static int register_ffs(int ep0)
{
    struct descriptors d = {
        .head = { htole32(FUNCTIONFS_DESCRIPTORS_MAGIC_V2), htole32(sizeof(d)), htole32(FUNCTIONFS_HAS_FS_DESC | FUNCTIONFS_HAS_HS_DESC) },
        .fs_count = htole32(3),
        .hs_count = htole32(3),
        .fs = speed(64),
        .hs = speed(512),
    };

    struct strings s = {
        .head = { htole32(FUNCTIONFS_STRINGS_MAGIC), htole32(sizeof(s)), htole32(1), htole32(1) },
        .lang = htole16(0x0409),
        .name = INTERFACE_NAME,
    };

    if(write_record(ep0, &d, sizeof(d)))
    {
        return -1;
    }

    return write_record(ep0, &s, sizeof(s));
}

static void *usb_commands(void*)
{
    unsigned char buf[512];
    char line[256];
    size_t used = 0;
    int invalid = 0;
    unsigned int last = 0;

    for(;;)
    {
        if(!atomic_load(&enabled))
        {
            usleep(20000);
            continue;
        }

        unsigned int current = atomic_load(&generation);
        if(current != last)
        {
            used = 0; invalid = 0;
            reset_session();
            last = current;
        }

        ssize_t n = read(usb_out, buf, sizeof(buf));
        if(n < 0 && errno == EINTR)
        {
            continue;
        }
        if(n <= 0)
        {
            used = 0; invalid = 0;
            reset_session();
            usleep(20000);
            continue;
        }

        if(!atomic_load(&enabled) || current != atomic_load(&generation))
        {
            continue;
        }

        session = current;
        for(ssize_t i = 0; i < n; ++i)
        {
            if(buf[i] == '\n')
            {
                reply_failed = 0;
                if(!atomic_load(&enabled) || current != atomic_load(&generation))
                {
                    break;
                }
                if(invalid)
                {
                    reply("Error", "Invalid or oversized command");
                }
                else
                {
                    if(used && line[used-1] == '\r')
                    {
                        --used;
                    }

                    line[used] = 0;
                    if((!strncmp(line, "SendPayload ", 12) || !strncmp(line, "SendSystem ", 11)) && i + 1 != n)
                    {
                        reply("Error", "Binary upload must follow readiness response");
                    }
                    else command(line);
                }

                used = 0;
                invalid = 0;

                if(reply_failed)
                {
                    break;
                }
            }
            else if(buf[i] == 0 || used == sizeof(line)-1)
            {
                invalid = 1;
            }
            else if(!invalid)
            {
                line[used++] = (char)buf[i];
            }
        }
    }

    return NULL;
}

int main(void)
{
    if(geteuid() != 0)
    {
        fprintf(stderr, "restored requires root\n");
        return 1;
    }

    ui_start();

    int ep0 = open(FFS "/ep0", O_RDWR | O_CLOEXEC);
    if(ep0 < 0)
    {
        perror("open FunctionFS ep0");
        return 1;
    }
    if(register_ffs(ep0))
    {
        perror("register FunctionFS descriptors");
        goto fail;
    }

    usb_out = open(FFS "/ep1", O_RDWR | O_CLOEXEC);
    usb_in = open(FFS "/ep2", O_RDWR | O_CLOEXEC);
    if(usb_out < 0 || usb_in < 0)
    {
        perror("open FunctionFS bulk endpoints");
        goto fail;
    }

    int bind = open(UDC, O_WRONLY | O_CLOEXEC);
    if(bind < 0)
    {
        perror("open gadget UDC");
        goto fail;
    }

    int rc = write_record(bind, UDC_NAME "\n", sizeof(UDC_NAME));
    int saved = errno; close(bind); errno = saved;
    if(rc)
    {
        perror("bind gadget UDC");
        goto fail;
    }

    pthread_t worker;
    rc = pthread_create(&worker, NULL, usb_commands, NULL);
    if(rc)
    {
        errno = rc;
        perror("USB worker");
        goto fail;
    }

    fprintf(stderr, "restored: USB gadget bound, waiting for host\n");
    for(;;)
    {
        struct usb_functionfs_event event;
        ssize_t n = read(ep0, &event, sizeof(event));
        if(n < 0 && errno == EINTR)
        {
            continue;
        }

        if(n != sizeof(event))
        {
            if(n < 0)
            {
                perror("FunctionFS events");
            }
            break;
        }

        switch(event.type)
        {
            case FUNCTIONFS_ENABLE:
                atomic_fetch_add(&generation, 1);
                atomic_store(&enabled, 1);
                fprintf(stderr, "restored: USB configured\n");
                break;
            case FUNCTIONFS_DISABLE:
            case FUNCTIONFS_UNBIND:
                atomic_store(&enabled, 0);
                atomic_fetch_add(&generation, 1);
                break;
            case FUNCTIONFS_SETUP:
            {
                char dummy = 0;
                if(event.u.setup.bRequestType & USB_DIR_IN)
                {
                    read(ep0, &dummy, 0);
                }
                else
                {
                    write(ep0, &dummy, 0);
                }
                break;
            }
            default:
                break;
        }
    }

    atomic_store(&enabled, 0);
    return 1;

fail:
    if(usb_in >= 0)
    {
        close(usb_in);
    }
    if(usb_out >= 0)
    {
        close(usb_out);
    }
    close(ep0);

    return 1;
}
