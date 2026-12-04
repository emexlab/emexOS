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

#include <errno.h>
#include <poll.h>
#include <pthread.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <libusb.h>

#ifdef __linux__
#include <dlfcn.h>
#endif
#define UDC_DEFAULT_SOCK_PATH   "/tmp/emex64-udc.sock"
#define SHIM_MAGIC              0x454D455855444330ULL*   /* "EMEXUDC0" */*
#define SHIM_CFG_MAGIC          0x454D455843464730ULL*   /* "EMEXCFG0" */*
#ifdef __APPLE__
#define DYLD_INTERPOSE(_replacement, _replacee) \
    __attribute__((used)) static struct { \
        const void *replacement; \
        const void *replacee; \
    } _interpose_##_replacee \
    __attribute__((section("__DATA,__interpose,interposing"))) = { \
        (const void *)(unsigned long)&_replacement, \
        (const void *)(unsigned long)&_replacee \
    };
#elif defined(__linux__)
/* Resolve the underlying library once; never recurse into our own exports. */
static pthread_once_t real_usb_once = PTHREAD_ONCE_INIT;
static __typeof__(&libusb_get_device_list) real_libusb_get_device_list;
static __typeof__(&libusb_free_device_list) real_libusb_free_device_list;
static __typeof__(&libusb_ref_device) real_libusb_ref_device;
static __typeof__(&libusb_unref_device) real_libusb_unref_device;
static __typeof__(&libusb_get_bus_number) real_libusb_get_bus_number;
static __typeof__(&libusb_get_device_address) real_libusb_get_device_address;
static __typeof__(&libusb_get_port_numbers) real_libusb_get_port_numbers;
static __typeof__(&libusb_get_device_speed) real_libusb_get_device_speed;
static __typeof__(&libusb_get_device_descriptor) real_libusb_get_device_descriptor;
static __typeof__(&libusb_get_config_descriptor) real_libusb_get_config_descriptor;
static __typeof__(&libusb_get_active_config_descriptor) real_libusb_get_active_config_descriptor;
static __typeof__(&libusb_free_config_descriptor) real_libusb_free_config_descriptor;
static __typeof__(&libusb_open) real_libusb_open;
static __typeof__(&libusb_close) real_libusb_close;
static __typeof__(&libusb_get_configuration) real_libusb_get_configuration;
static __typeof__(&libusb_set_configuration) real_libusb_set_configuration;
static __typeof__(&libusb_claim_interface) real_libusb_claim_interface;
static __typeof__(&libusb_release_interface) real_libusb_release_interface;
static __typeof__(&libusb_set_interface_alt_setting) real_libusb_set_interface_alt_setting;
static __typeof__(&libusb_reset_device) real_libusb_reset_device;
static __typeof__(&libusb_control_transfer) real_libusb_control_transfer;
static __typeof__(&libusb_get_string_descriptor_ascii) real_libusb_get_string_descriptor_ascii;
static __typeof__(&libusb_bulk_transfer) real_libusb_bulk_transfer;

static void resolve_real_usb(void)
{
    real_libusb_get_device_list = (__typeof__(real_libusb_get_device_list))dlsym(RTLD_NEXT, "libusb_get_device_list");
    real_libusb_free_device_list = (__typeof__(real_libusb_free_device_list))dlsym(RTLD_NEXT, "libusb_free_device_list");
    real_libusb_ref_device = (__typeof__(real_libusb_ref_device))dlsym(RTLD_NEXT, "libusb_ref_device");
    real_libusb_unref_device = (__typeof__(real_libusb_unref_device))dlsym(RTLD_NEXT, "libusb_unref_device");
    real_libusb_get_bus_number = (__typeof__(real_libusb_get_bus_number))dlsym(RTLD_NEXT, "libusb_get_bus_number");
    real_libusb_get_device_address = (__typeof__(real_libusb_get_device_address))dlsym(RTLD_NEXT, "libusb_get_device_address");
    real_libusb_get_port_numbers = (__typeof__(real_libusb_get_port_numbers))dlsym(RTLD_NEXT, "libusb_get_port_numbers");
    real_libusb_get_device_speed = (__typeof__(real_libusb_get_device_speed))dlsym(RTLD_NEXT, "libusb_get_device_speed");
    real_libusb_get_device_descriptor = (__typeof__(real_libusb_get_device_descriptor))dlsym(RTLD_NEXT, "libusb_get_device_descriptor");
    real_libusb_get_config_descriptor = (__typeof__(real_libusb_get_config_descriptor))dlsym(RTLD_NEXT, "libusb_get_config_descriptor");
    real_libusb_get_active_config_descriptor = (__typeof__(real_libusb_get_active_config_descriptor))dlsym(RTLD_NEXT, "libusb_get_active_config_descriptor");
    real_libusb_free_config_descriptor = (__typeof__(real_libusb_free_config_descriptor))dlsym(RTLD_NEXT, "libusb_free_config_descriptor");
    real_libusb_open = (__typeof__(real_libusb_open))dlsym(RTLD_NEXT, "libusb_open");
    real_libusb_close = (__typeof__(real_libusb_close))dlsym(RTLD_NEXT, "libusb_close");
    real_libusb_get_configuration = (__typeof__(real_libusb_get_configuration))dlsym(RTLD_NEXT, "libusb_get_configuration");
    real_libusb_set_configuration = (__typeof__(real_libusb_set_configuration))dlsym(RTLD_NEXT, "libusb_set_configuration");
    real_libusb_claim_interface = (__typeof__(real_libusb_claim_interface))dlsym(RTLD_NEXT, "libusb_claim_interface");
    real_libusb_release_interface = (__typeof__(real_libusb_release_interface))dlsym(RTLD_NEXT, "libusb_release_interface");
    real_libusb_set_interface_alt_setting = (__typeof__(real_libusb_set_interface_alt_setting))dlsym(RTLD_NEXT, "libusb_set_interface_alt_setting");
    real_libusb_reset_device = (__typeof__(real_libusb_reset_device))dlsym(RTLD_NEXT, "libusb_reset_device");
    real_libusb_control_transfer = (__typeof__(real_libusb_control_transfer))dlsym(RTLD_NEXT, "libusb_control_transfer");
    real_libusb_get_string_descriptor_ascii = (__typeof__(real_libusb_get_string_descriptor_ascii))dlsym(RTLD_NEXT, "libusb_get_string_descriptor_ascii");
    real_libusb_bulk_transfer = (__typeof__(real_libusb_bulk_transfer))dlsym(RTLD_NEXT, "libusb_bulk_transfer");
    /* All of these are required libusb 1.0 entry points. */
    if(!real_libusb_get_device_list) { fprintf(stderr, "udc-shim: missing libusb_get_device_list\n"); abort(); }
    if(!real_libusb_free_device_list) { fprintf(stderr, "udc-shim: missing libusb_free_device_list\n"); abort(); }
    if(!real_libusb_ref_device) { fprintf(stderr, "udc-shim: missing libusb_ref_device\n"); abort(); }
    if(!real_libusb_unref_device) { fprintf(stderr, "udc-shim: missing libusb_unref_device\n"); abort(); }
    if(!real_libusb_get_bus_number) { fprintf(stderr, "udc-shim: missing libusb_get_bus_number\n"); abort(); }
    if(!real_libusb_get_device_address) { fprintf(stderr, "udc-shim: missing libusb_get_device_address\n"); abort(); }
    if(!real_libusb_get_port_numbers) { fprintf(stderr, "udc-shim: missing libusb_get_port_numbers\n"); abort(); }
    if(!real_libusb_get_device_speed) { fprintf(stderr, "udc-shim: missing libusb_get_device_speed\n"); abort(); }
    if(!real_libusb_get_device_descriptor) { fprintf(stderr, "udc-shim: missing libusb_get_device_descriptor\n"); abort(); }
    if(!real_libusb_get_config_descriptor) { fprintf(stderr, "udc-shim: missing libusb_get_config_descriptor\n"); abort(); }
    if(!real_libusb_get_active_config_descriptor) { fprintf(stderr, "udc-shim: missing libusb_get_active_config_descriptor\n"); abort(); }
    if(!real_libusb_free_config_descriptor) { fprintf(stderr, "udc-shim: missing libusb_free_config_descriptor\n"); abort(); }
    if(!real_libusb_open) { fprintf(stderr, "udc-shim: missing libusb_open\n"); abort(); }
    if(!real_libusb_close) { fprintf(stderr, "udc-shim: missing libusb_close\n"); abort(); }
    if(!real_libusb_get_configuration) { fprintf(stderr, "udc-shim: missing libusb_get_configuration\n"); abort(); }
    if(!real_libusb_set_configuration) { fprintf(stderr, "udc-shim: missing libusb_set_configuration\n"); abort(); }
    if(!real_libusb_claim_interface) { fprintf(stderr, "udc-shim: missing libusb_claim_interface\n"); abort(); }
    if(!real_libusb_release_interface) { fprintf(stderr, "udc-shim: missing libusb_release_interface\n"); abort(); }
    if(!real_libusb_set_interface_alt_setting) { fprintf(stderr, "udc-shim: missing libusb_set_interface_alt_setting\n"); abort(); }
    if(!real_libusb_reset_device) { fprintf(stderr, "udc-shim: missing libusb_reset_device\n"); abort(); }
    if(!real_libusb_control_transfer) { fprintf(stderr, "udc-shim: missing libusb_control_transfer\n"); abort(); }
    if(!real_libusb_get_string_descriptor_ascii) { fprintf(stderr, "udc-shim: missing libusb_get_string_descriptor_ascii\n"); abort(); }
    if(!real_libusb_bulk_transfer) { fprintf(stderr, "udc-shim: missing libusb_bulk_transfer\n"); abort(); }
}

#define DYLD_INTERPOSE(replacement, replacee) /* ELF exports below */
#define libusb_get_device_list real_libusb_get_device_list
#define libusb_free_device_list real_libusb_free_device_list
#define libusb_ref_device real_libusb_ref_device
#define libusb_unref_device real_libusb_unref_device
#define libusb_get_bus_number real_libusb_get_bus_number
#define libusb_get_device_address real_libusb_get_device_address
#define libusb_get_port_numbers real_libusb_get_port_numbers
#define libusb_get_device_speed real_libusb_get_device_speed
#define libusb_get_device_descriptor real_libusb_get_device_descriptor
#define libusb_get_config_descriptor real_libusb_get_config_descriptor
#define libusb_get_active_config_descriptor real_libusb_get_active_config_descriptor
#define libusb_free_config_descriptor real_libusb_free_config_descriptor
#define libusb_open real_libusb_open
#define libusb_close real_libusb_close
#define libusb_get_configuration real_libusb_get_configuration
#define libusb_set_configuration real_libusb_set_configuration
#define libusb_claim_interface real_libusb_claim_interface
#define libusb_release_interface real_libusb_release_interface
#define libusb_set_interface_alt_setting real_libusb_set_interface_alt_setting
#define libusb_reset_device real_libusb_reset_device
#define libusb_control_transfer real_libusb_control_transfer
#define libusb_get_string_descriptor_ascii real_libusb_get_string_descriptor_ascii
#define libusb_bulk_transfer real_libusb_bulk_transfer
#else
#error Unsupported host platform
#endif

enum {
    UDC_WIRE_ATTACH    = 1,
    UDC_WIRE_DETACH    = 2,
    UDC_WIRE_BUS_RESET = 3,
    UDC_WIRE_SETUP     = 4,
    UDC_WIRE_BULK_OUT  = 5,
    UDC_WIRE_BULK_IN   = 6,
    UDC_WIRE_COMPLETE  = 7,
};
enum {
    UDC_WIRE_STAT_ACK   = 0,
    UDC_WIRE_STAT_STALL = 1,
    UDC_WIRE_STAT_NAK   = 2,
};
typedef struct __attribute__((packed)) {
    uint32_t type;
    uint32_t seq;
    uint8_t ep;
    uint8_t status;
    uint16_t flags;
    uint32_t length;
} udc_wire_hdr_t;
typedef struct {
    uint64_t magic;
    int refcnt;
} shim_obj_t;
typedef struct {
    uint64_t                        magic;
    struct libusb_config_descriptor desc;
} shim_cfg_wrap_t;
static struct {
    pthread_mutex_t lock;
    int listen_fd;
    int conn_fd;
    bool attached;
    uint32_t seq;
    shim_obj_t dev;
    shim_obj_t handle;
} g_udc = {
    .lock = PTHREAD_MUTEX_INITIALIZER,
    .listen_fd = -1,
    .conn_fd = -1,
    .attached = false,
    .seq = 1,
    .dev = { .magic = SHIM_MAGIC, .refcnt = 1 },
    .handle = { .magic = SHIM_MAGIC, .refcnt = 1 },
};
static inline bool is_shim_dev(const void *p)
{
    return p == (const void *)&g_udc.dev;
}

static inline bool is_shim_handle(const void *p)
{
    return p == (const void *)&g_udc.handle;
}

static bool write_exact(int fd,
                        const void *buf,
                        size_t len)
{
    const uint8_t *p = (const uint8_t *)buf;
    size_t sent = 0;
    while(sent < len)
    {
        #ifdef __linux__
        ssize_t n = send(fd, p + sent, len - sent, MSG_NOSIGNAL);
#else
        ssize_t n = write(fd, p + sent, len - sent);
#endif
        if(n <= 0)
        {
            return false;
        }
        sent += (size_t)n;
    }
    return true;
}

static bool read_exact(int fd,
                       void *buf,
                       size_t len)
{
    uint8_t *p = (uint8_t *)buf;
    size_t got = 0;
    while(got < len)
    {
        ssize_t n = read(fd, p + got, len - got);
        if(n <= 0)
        {
            return false;
        }
        got += (size_t)n;
    }
    return true;
}

static void shim_drop_conn_locked(void)
{
    if(g_udc.conn_fd >= 0)
    {
        close(g_udc.conn_fd);
        g_udc.conn_fd = -1;
    }
    g_udc.attached = false;
}

static void shim_poll_socket_locked(int timeout_ms)
{
    if(g_udc.listen_fd < 0)
    {
        return;
    }
    if(g_udc.conn_fd < 0)
    {
        struct pollfd pfd = { .fd = g_udc.listen_fd, .events = POLLIN };
        if(poll(&pfd, 1, timeout_ms) > 0 && (pfd.revents & POLLIN))
        {
            int fd = accept(g_udc.listen_fd, NULL, NULL);
            if(fd >= 0)
            {
                g_udc.conn_fd = fd;
                g_udc.attached = true;
            }
        }
    }
    while(g_udc.conn_fd >= 0)
    {
        struct pollfd pfd = { .fd = g_udc.conn_fd, .events = POLLIN };
        if(poll(&pfd, 1, 0) <= 0)
        {
            break;
        }
        udc_wire_hdr_t hdr;
        if(!read_exact(g_udc.conn_fd, &hdr, sizeof(hdr)))
        {
            shim_drop_conn_locked();
            break;
        }
        if(hdr.length > 0)
        {
            uint8_t *discard = malloc(hdr.length);
            if(discard == NULL || !read_exact(g_udc.conn_fd, discard, hdr.length))
            {
                free(discard);
                shim_drop_conn_locked();
                break;
            }
            free(discard);
        }
        if(hdr.type == UDC_WIRE_ATTACH)
        {
            g_udc.attached = true;
        }
        else if(hdr.type == UDC_WIRE_DETACH)
        {
            g_udc.attached = false;
        }
    }
}

static int shim_rpc_locked(uint32_t type,
                           uint8_t ep,
                           const void *tx,
                           uint32_t tx_len,
                           void *rx,
                           uint32_t rx_cap,
                           uint32_t *rx_len_out,
                           unsigned int timeout_ms)
{
    shim_poll_socket_locked(0);
    if(g_udc.conn_fd < 0 || !g_udc.attached)
    {
        return LIBUSB_ERROR_NO_DEVICE;
    }
    bool trace = getenv("EMEX64_UDC_TRACE") != NULL && strcmp(getenv("EMEX64_UDC_TRACE"), "1") == 0;
    uint32_t seq = g_udc.seq++;
    if(trace && type == UDC_WIRE_SETUP && tx != NULL && tx_len >= 8)
    {
        const uint8_t *p = tx;
        fprintf(stderr, "[udc-shim] seq=%u setup=%02x %02x %02x %02x %02x %02x %02x %02x\n", seq, p[0], p[1], p[2], p[3], p[4], p[5], p[6], p[7]);
    }
    udc_wire_hdr_t req = {
        .type = type,
        .seq = seq,
        .ep = ep,
        .status = 0,
        .flags  = 0,
        .length = tx_len,
    };
    if(!write_exact(g_udc.conn_fd, &req, sizeof(req)) || (tx_len > 0 && tx != NULL && !write_exact(g_udc.conn_fd, tx, tx_len)))
    {
        shim_drop_conn_locked();
        return LIBUSB_ERROR_IO;
    }
    int wait_ms = (timeout_ms == 0) ? 5000 : (int)timeout_ms;
    for(;;)
    {
        struct pollfd pfd = { .fd = g_udc.conn_fd, .events = POLLIN };
        int rc = poll(&pfd, 1, wait_ms);
        if(rc == 0)
        {
            return LIBUSB_ERROR_TIMEOUT;
        }
        if(rc < 0)
        {
            if(errno == EINTR)
            {
                continue;
            }
            shim_drop_conn_locked();
            return LIBUSB_ERROR_IO;
        }
        udc_wire_hdr_t resp;
        if(!read_exact(g_udc.conn_fd, &resp, sizeof(resp)))
        {
            shim_drop_conn_locked();
            return LIBUSB_ERROR_IO;
        }
        if(resp.type == UDC_WIRE_ATTACH)
        {
            g_udc.attached = true;
            continue;
        }
        if(resp.type == UDC_WIRE_DETACH)
        {
            g_udc.attached = false;
            return LIBUSB_ERROR_NO_DEVICE;
        }
        if(resp.type != UDC_WIRE_COMPLETE || resp.seq != seq)
        {
            if(resp.length > 0)
            {
                uint8_t *skip = malloc(resp.length);
                if(skip == NULL || !read_exact(g_udc.conn_fd, skip, resp.length))
                {
                    free(skip);
                    shim_drop_conn_locked();
                    return LIBUSB_ERROR_IO;
                }
                free(skip);
            }
            continue;
        }
        if(resp.length > 0)
        {
            uint32_t copy_len = resp.length < rx_cap ? resp.length : rx_cap;
            if(copy_len > 0 && rx != NULL)
            {
                if(!read_exact(g_udc.conn_fd, rx, copy_len))
                {
                    shim_drop_conn_locked();
                    return LIBUSB_ERROR_IO;
                }
            }
            if(resp.length > copy_len)
            {
                uint32_t rem = resp.length - copy_len;
                uint8_t *skip = malloc(rem);
                if(skip == NULL || !read_exact(g_udc.conn_fd, skip, rem))
                {
                    free(skip);
                    shim_drop_conn_locked();
                    return LIBUSB_ERROR_IO;
                }
                free(skip);
            }
        }
        if(rx_len_out != NULL)
        {
            *rx_len_out = resp.length < rx_cap ? resp.length : rx_cap;
        }
        if(trace)
        {
            fprintf(stderr, "[udc-shim] seq=%u status=%u reply=%u bytes\n", seq, (unsigned)resp.status, resp.length);
        }
        if(resp.status == UDC_WIRE_STAT_STALL)
        {
            return LIBUSB_ERROR_PIPE;
        }
        if(resp.status == UDC_WIRE_STAT_NAK)
        {
            return LIBUSB_ERROR_TIMEOUT;
        }
        return LIBUSB_SUCCESS;
    }
}

__attribute__((constructor))
static void shim_ctor(void)
{
    const char *path = getenv("EMEX64_UDC_SOCK");
    if(path == NULL || path[0] == '\0')
    {
        path = UDC_DEFAULT_SOCK_PATH;
    }
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if(fd < 0)
    {
        return;
    }
    unlink(path);
    struct sockaddr_un addr = { 0 };
    addr.sun_family = AF_UNIX;
    strncpy(addr.sun_path, path, sizeof(addr.sun_path) - 1);
    if(bind(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0 || listen(fd, 1) < 0)
    {
        close(fd);
        return;
    }
    pthread_mutex_lock(&g_udc.lock);
    g_udc.listen_fd = fd;
    shim_poll_socket_locked(500);
    pthread_mutex_unlock(&g_udc.lock);
}

__attribute__((destructor))
static void shim_dtor(void)
{
    const char *path = getenv("EMEX64_UDC_SOCK");
    if(path == NULL || path[0] == '\0')
    {
        path = UDC_DEFAULT_SOCK_PATH;
    }
    pthread_mutex_lock(&g_udc.lock);
    shim_drop_conn_locked();
    if(g_udc.listen_fd >= 0)
    {
        close(g_udc.listen_fd);
        g_udc.listen_fd = -1;
    }
    pthread_mutex_unlock(&g_udc.lock);
    unlink(path);
}

static ssize_t my_libusb_get_device_list(libusb_context *ctx,
                                         libusb_device ***list)
{
    libusb_device **real_list = NULL;
    ssize_t real_cnt = libusb_get_device_list(ctx, &real_list);
    if(real_cnt < 0)
    {
        real_cnt = 0;
    }
    pthread_mutex_lock(&g_udc.lock);
    shim_poll_socket_locked(250);
    bool has_udc = (g_udc.conn_fd >= 0 && g_udc.attached);
    pthread_mutex_unlock(&g_udc.lock);
    ssize_t total = real_cnt + (has_udc ? 1 : 0);
    libusb_device **out = calloc((size_t)total + 1, sizeof(libusb_device *));
    if(out == NULL)
    {
        if(real_list != NULL)
        {
            libusb_free_device_list(real_list, 1);
        }
        return LIBUSB_ERROR_NO_MEM;
    }
    for(ssize_t i = 0; i < real_cnt; i++)
    {
        out[i] = real_list[i];
    }
    if(real_list != NULL)
    {
        libusb_free_device_list(real_list, 0);
    }
    if(has_udc)
    {
        out[real_cnt] = (libusb_device *)&g_udc.dev;
    }
    *list = out;
    return total;
}

DYLD_INTERPOSE(my_libusb_get_device_list, libusb_get_device_list)
static void my_libusb_free_device_list(libusb_device **list,
                                       int unref_devices)
{
    if(list == NULL)
    {
        return;
    }
    if(unref_devices)
    {
        for(size_t i = 0; list[i] != NULL; i++)
        {
            if(!is_shim_dev(list[i]))
            {
                libusb_unref_device(list[i]);
            }
        }
    }
    free(list);
}

DYLD_INTERPOSE(my_libusb_free_device_list, libusb_free_device_list)
static libusb_device *my_libusb_ref_device(libusb_device *dev)
{
    return is_shim_dev(dev) ? dev : libusb_ref_device(dev);
}

DYLD_INTERPOSE(my_libusb_ref_device, libusb_ref_device)
static void my_libusb_unref_device(libusb_device *dev)
{
    if(!is_shim_dev(dev))
    {
        libusb_unref_device(dev);
    }
}

DYLD_INTERPOSE(my_libusb_unref_device, libusb_unref_device)
static uint8_t my_libusb_get_bus_number(libusb_device *dev)
{
    return is_shim_dev(dev) ? 20 : libusb_get_bus_number(dev);
}

DYLD_INTERPOSE(my_libusb_get_bus_number, libusb_get_bus_number)
static uint8_t my_libusb_get_device_address(libusb_device *dev)
{
    return is_shim_dev(dev) ? 1 : libusb_get_device_address(dev);
}

DYLD_INTERPOSE(my_libusb_get_device_address, libusb_get_device_address)
static int my_libusb_get_port_numbers(libusb_device *dev,
                                      uint8_t *ports,
                                      int ports_len)
{
    if(is_shim_dev(dev))
    {
        if(ports != NULL && ports_len > 0)
        {
            ports[0] = 1;
        }
        return 1;
    }
    return libusb_get_port_numbers(dev, ports, ports_len);
}

DYLD_INTERPOSE(my_libusb_get_port_numbers, libusb_get_port_numbers)
static int my_libusb_get_device_speed(libusb_device *dev)
{
    return is_shim_dev(dev) ? LIBUSB_SPEED_HIGH : libusb_get_device_speed(dev);
}

DYLD_INTERPOSE(my_libusb_get_device_speed, libusb_get_device_speed)
static int my_libusb_get_device_descriptor(libusb_device *dev,
                                           struct libusb_device_descriptor *desc)
{
    if(!is_shim_dev(dev))
    {
        return libusb_get_device_descriptor(dev, desc);
    }
    uint8_t setup[8] = { 0x80, 0x06, 0x00, 0x01, 0x00, 0x00, 18, 0x00 };
    uint8_t raw[18] = { 0 };
    uint32_t got = 0;
    pthread_mutex_lock(&g_udc.lock);
    int rc = shim_rpc_locked(UDC_WIRE_SETUP, 0x00, setup, sizeof(setup), raw, sizeof(raw), &got, 1000);
    pthread_mutex_unlock(&g_udc.lock);
    if(rc != LIBUSB_SUCCESS || got < 18)
    {
        return rc != LIBUSB_SUCCESS ? rc : LIBUSB_ERROR_IO;
    }
    desc->bLength            = raw[0];
    desc->bDescriptorType    = raw[1];
    desc->bcdUSB             = (uint16_t)(raw[2] | (raw[3] << 8));
    desc->bDeviceClass       = raw[4];
    desc->bDeviceSubClass    = raw[5];
    desc->bDeviceProtocol    = raw[6];
    desc->bMaxPacketSize0    = raw[7];
    desc->idVendor           = (uint16_t)(raw[8] | (raw[9] << 8));
    desc->idProduct          = (uint16_t)(raw[10] | (raw[11] << 8));
    desc->bcdDevice          = (uint16_t)(raw[12] | (raw[13] << 8));
    desc->iManufacturer      = raw[14];
    desc->iProduct           = raw[15];
    desc->iSerialNumber      = raw[16];
    desc->bNumConfigurations = raw[17];
    return LIBUSB_SUCCESS;
}

DYLD_INTERPOSE(my_libusb_get_device_descriptor, libusb_get_device_descriptor)
static int shim_build_config_descriptor(uint8_t config_index,
                                        struct libusb_config_descriptor **config)
{
    uint8_t setup[8] = { 0x80, 0x06, config_index, 0x02, 0x00, 0x00, 0x00, 0x01 };
    uint8_t raw[256] = { 0 };
    uint32_t got = 0;
    pthread_mutex_lock(&g_udc.lock);
    int rc = shim_rpc_locked(UDC_WIRE_SETUP, 0x00, setup, sizeof(setup), raw, sizeof(raw), &got, 1000);
    pthread_mutex_unlock(&g_udc.lock);
    if(rc != LIBUSB_SUCCESS || got < 9 || raw[1] != 0x02)
    {
        return rc != LIBUSB_SUCCESS ? rc : LIBUSB_ERROR_IO;
    }
    shim_cfg_wrap_t *wrap = calloc(1, sizeof(shim_cfg_wrap_t));
    if(wrap == NULL)
    {
        return LIBUSB_ERROR_NO_MEM;
    }
    wrap->magic = SHIM_CFG_MAGIC;
    struct libusb_config_descriptor *cfg = &wrap->desc;
    cfg->bLength             = raw[0];
    cfg->bDescriptorType     = raw[1];
    cfg->wTotalLength        = (uint16_t)(raw[2] | (raw[3] << 8));
    cfg->bNumInterfaces      = raw[4];
    cfg->bConfigurationValue = raw[5];
    cfg->iConfiguration      = raw[6];
    cfg->bmAttributes        = raw[7];
    cfg->MaxPower            = raw[8];
    uint32_t total = cfg->wTotalLength < got ? cfg->wTotalLength : got;
    struct libusb_interface *ifaces = calloc(cfg->bNumInterfaces ? cfg->bNumInterfaces : 1, sizeof(struct libusb_interface));
    if(ifaces == NULL)
    {
        free(wrap);
        return LIBUSB_ERROR_NO_MEM;
    }
    cfg->interface = ifaces;
    struct libusb_interface_descriptor *cur_alt = NULL;
    uint32_t pos = raw[0];
    while(pos + 2 <= total)
    {
        uint8_t dlen  = raw[pos];
        uint8_t dtype = raw[pos + 1];
        if(dlen < 2 || pos + dlen > total)
        {
            break;
        }
        if(dtype == 0x04 && dlen >= 9)
        {
            uint8_t if_num = raw[pos + 2];
            if(if_num < cfg->bNumInterfaces)
            {
                struct libusb_interface *iface = &ifaces[if_num];
                int idx = iface->num_altsetting;
                struct libusb_interface_descriptor *alts = realloc((void *)iface->altsetting, (size_t)(idx + 1) * sizeof(*alts));
                if(alts != NULL)
                {
                    iface->altsetting = alts;
                    iface->num_altsetting = idx + 1;
                    cur_alt = &alts[idx];
                    memset(cur_alt, 0, sizeof(*cur_alt));
                    cur_alt->bLength            = raw[pos + 0];
                    cur_alt->bDescriptorType    = raw[pos + 1];
                    cur_alt->bInterfaceNumber   = raw[pos + 2];
                    cur_alt->bAlternateSetting  = raw[pos + 3];
                    cur_alt->bNumEndpoints      = 0;
                    cur_alt->bInterfaceClass    = raw[pos + 5];
                    cur_alt->bInterfaceSubClass = raw[pos + 6];
                    cur_alt->bInterfaceProtocol = raw[pos + 7];
                    cur_alt->iInterface         = raw[pos + 8];
                }
            }
        }
        else if(dtype == 0x05 && dlen >= 7 && cur_alt != NULL)
        {
            int eidx = cur_alt->bNumEndpoints;
            struct libusb_endpoint_descriptor *eps = realloc((void *)cur_alt->endpoint, (size_t)(eidx + 1) * sizeof(*eps));
            if(eps != NULL)
            {
                cur_alt->endpoint = eps;
                cur_alt->bNumEndpoints = (uint8_t)(eidx + 1);
                struct libusb_endpoint_descriptor *ep = &eps[eidx];
                memset(ep, 0, sizeof(*ep));
                ep->bLength          = raw[pos + 0];
                ep->bDescriptorType  = raw[pos + 1];
                ep->bEndpointAddress = raw[pos + 2];
                ep->bmAttributes     = raw[pos + 3];
                ep->wMaxPacketSize   = (uint16_t)(raw[pos + 4] | (raw[pos + 5] << 8));
                ep->bInterval        = raw[pos + 6];
            }
        }
        else if(cur_alt != NULL)
        {
            unsigned char *ex = realloc((void *)cur_alt->extra, (size_t)cur_alt->extra_length + dlen);
            if(ex != NULL)
            {
                memcpy(ex + cur_alt->extra_length, raw + pos, dlen);
                cur_alt->extra = ex;
                cur_alt->extra_length += dlen;
            }
        }
        pos += dlen;
    }
    *config = cfg;
    return LIBUSB_SUCCESS;
}

static int my_libusb_get_config_descriptor(libusb_device *dev,
                                           uint8_t config_index,
                                           struct libusb_config_descriptor **config)
{
    if(!is_shim_dev(dev))
    {
        return libusb_get_config_descriptor(dev, config_index, config);
    }
    return shim_build_config_descriptor(config_index, config);
}

DYLD_INTERPOSE(my_libusb_get_config_descriptor, libusb_get_config_descriptor)
static int my_libusb_get_active_config_descriptor(libusb_device *dev,
                                                  struct libusb_config_descriptor **config)
{
    if(!is_shim_dev(dev))
    {
        return libusb_get_active_config_descriptor(dev, config);
    }
    return shim_build_config_descriptor(0, config);
}

DYLD_INTERPOSE(my_libusb_get_active_config_descriptor, libusb_get_active_config_descriptor)
static void my_libusb_free_config_descriptor(struct libusb_config_descriptor *config)
{
    if(config == NULL)
    {
        return;
    }
    shim_cfg_wrap_t *wrap = (shim_cfg_wrap_t *)((uint8_t *)config - offsetof(shim_cfg_wrap_t, desc));
    if(wrap->magic != SHIM_CFG_MAGIC)
    {
        libusb_free_config_descriptor(config);
        return;
    }
    if(config->interface != NULL)
    {
        for(uint8_t i = 0; i < config->bNumInterfaces; i++)
        {
            const struct libusb_interface *iface = &config->interface[i];
            for(int a = 0; a < iface->num_altsetting; a++)
            {
                const struct libusb_interface_descriptor *alt = &iface->altsetting[a];
                free((void *)alt->endpoint);
                free((void *)alt->extra);
            }
            free((void *)iface->altsetting);
        }
        free((void *)config->interface);
    }
    free((void *)config->extra);
    free(wrap);
}

DYLD_INTERPOSE(my_libusb_free_config_descriptor, libusb_free_config_descriptor)
static int my_libusb_open(libusb_device *dev,
                          libusb_device_handle **dev_handle)
{
    if(!is_shim_dev(dev))
    {
        return libusb_open(dev, dev_handle);
    }
    pthread_mutex_lock(&g_udc.lock);
    shim_poll_socket_locked(50);
    bool ok = (g_udc.conn_fd >= 0 && g_udc.attached);
    pthread_mutex_unlock(&g_udc.lock);
    if(!ok)
    {
        return LIBUSB_ERROR_NO_DEVICE;
    }
    *dev_handle = (libusb_device_handle *)&g_udc.handle;
    return LIBUSB_SUCCESS;
}

DYLD_INTERPOSE(my_libusb_open, libusb_open)
static void my_libusb_close(libusb_device_handle *dev_handle)
{
    if(!is_shim_handle(dev_handle))
    {
        libusb_close(dev_handle);
    }
}

DYLD_INTERPOSE(my_libusb_close, libusb_close)
static int my_libusb_get_configuration(libusb_device_handle *dev_handle,
                                       int *config)
{
    if(!is_shim_handle(dev_handle))
    {
        return libusb_get_configuration(dev_handle, config);
    }
    if(config == NULL)
    {
        return LIBUSB_ERROR_INVALID_PARAM;
    }
    /* Standard device GET_CONFIGURATION, one byte IN. */
    uint8_t setup[8] = { 0x80, 0x08, 0, 0, 0, 0, 1, 0 };
    uint8_t value = 0;
    uint32_t got = 0;
    pthread_mutex_lock(&g_udc.lock);
    int rc = shim_rpc_locked(UDC_WIRE_SETUP, 0, setup, sizeof(setup),
                             &value, sizeof(value), &got, 1000);
    pthread_mutex_unlock(&g_udc.lock);
    if(rc != LIBUSB_SUCCESS)
    {
        return rc;
    }
    if(got != 1)
    {
        return LIBUSB_ERROR_IO;
    }
    *config = value;
    return LIBUSB_SUCCESS;
}

DYLD_INTERPOSE(my_libusb_get_configuration, libusb_get_configuration)
static int my_libusb_set_configuration(libusb_device_handle *dev_handle,
                                       int configuration)
{
    if(!is_shim_handle(dev_handle))
    {
        return libusb_set_configuration(dev_handle, configuration);
    }
    uint8_t setup[8] = { 0x00, 0x09, (uint8_t)configuration, 0x00, 0x00, 0x00, 0x00, 0x00 };
    pthread_mutex_lock(&g_udc.lock);
    int rc = shim_rpc_locked(UDC_WIRE_SETUP, 0x00, setup, sizeof(setup), NULL, 0, NULL, 1000);
    pthread_mutex_unlock(&g_udc.lock);
    return rc;
}

DYLD_INTERPOSE(my_libusb_set_configuration, libusb_set_configuration)
static int my_libusb_claim_interface(libusb_device_handle *dev_handle,
                                     int interface_number)
{
    if(is_shim_handle(dev_handle))
    {
        (void)interface_number;
        return LIBUSB_SUCCESS;
    }
    return libusb_claim_interface(dev_handle, interface_number);
}

DYLD_INTERPOSE(my_libusb_claim_interface, libusb_claim_interface)
static int my_libusb_release_interface(libusb_device_handle *dev_handle,
                                       int interface_number)
{
    if(is_shim_handle(dev_handle))
    {
        (void)interface_number;
        return LIBUSB_SUCCESS;
    }
    return libusb_release_interface(dev_handle, interface_number);
}

DYLD_INTERPOSE(my_libusb_release_interface, libusb_release_interface)
static int my_libusb_set_interface_alt_setting(libusb_device_handle *dev_handle,
                                               int interface_number,
                                               int alternate_setting)
{
    if(!is_shim_handle(dev_handle))
    {
        return libusb_set_interface_alt_setting(dev_handle, interface_number, alternate_setting);
    }
    uint8_t setup[8] = { 0x01, 0x0B, (uint8_t)alternate_setting, 0x00, (uint8_t)interface_number, 0x00, 0x00, 0x00 };
    pthread_mutex_lock(&g_udc.lock);
    int rc = shim_rpc_locked(UDC_WIRE_SETUP, 0x00, setup, sizeof(setup), NULL, 0, NULL, 1000);
    pthread_mutex_unlock(&g_udc.lock);
    return rc;
}

DYLD_INTERPOSE(my_libusb_set_interface_alt_setting, libusb_set_interface_alt_setting)
static int my_libusb_reset_device(libusb_device_handle *dev_handle)
{
    if(!is_shim_handle(dev_handle))
    {
        return libusb_reset_device(dev_handle);
    }
    pthread_mutex_lock(&g_udc.lock);
    if(g_udc.conn_fd >= 0)
    {
        udc_wire_hdr_t hdr = {
            .type   = UDC_WIRE_BUS_RESET,
            .seq    = g_udc.seq++,
            .ep     = 0,
            .status = 0,
            .flags  = 0,
            .length = 0,
        };
        (void)write_exact(g_udc.conn_fd, &hdr, sizeof(hdr));
        usleep(20000);
        shim_poll_socket_locked(20);
    }
    bool still_attached = (g_udc.conn_fd >= 0 && g_udc.attached);
    pthread_mutex_unlock(&g_udc.lock);
    return still_attached ? LIBUSB_SUCCESS : LIBUSB_ERROR_NO_DEVICE;
}

DYLD_INTERPOSE(my_libusb_reset_device, libusb_reset_device)
static int my_libusb_control_transfer(libusb_device_handle *dev_handle,
                                      uint8_t request_type,
                                      uint8_t bRequest,
                                      uint16_t wValue,
                                      uint16_t wIndex,
                                      unsigned char *data,
                                      uint16_t wLength,
                                      unsigned int timeout)
{
    if(!is_shim_handle(dev_handle))
    {
        return libusb_control_transfer(dev_handle, request_type, bRequest, wValue, wIndex, data, wLength, timeout);
    }
    uint8_t packet[8 + 65536];
    packet[0] = request_type;
    packet[1] = bRequest;
    packet[2] = (uint8_t)(wValue & 0xFF);
    packet[3] = (uint8_t)(wValue >> 8);
    packet[4] = (uint8_t)(wIndex & 0xFF);
    packet[5] = (uint8_t)(wIndex >> 8);
    packet[6] = (uint8_t)(wLength & 0xFF);
    packet[7] = (uint8_t)(wLength >> 8);
    pthread_mutex_lock(&g_udc.lock);
    int rc;
    uint32_t got = 0;
    if(request_type & 0x80)
    {
        rc = shim_rpc_locked(UDC_WIRE_SETUP, 0x00, packet, 8, data, wLength, &got, timeout);
    }
    else
    {
        if(wLength > 0 && data != NULL)
        {
            memcpy(packet + 8, data, wLength);
        }
        rc = shim_rpc_locked(UDC_WIRE_SETUP, 0x00, packet, 8U + wLength, NULL, 0, NULL, timeout);
        got = wLength;
    }
    pthread_mutex_unlock(&g_udc.lock);
    return (rc == LIBUSB_SUCCESS) ? (int)got : rc;
}

DYLD_INTERPOSE(my_libusb_control_transfer, libusb_control_transfer)
static int my_libusb_get_string_descriptor_ascii(libusb_device_handle *dev_handle,
                                                   uint8_t desc_index,
                                                   unsigned char *data,
                                                   int length)
{
    if(!is_shim_handle(dev_handle))
    {
        return libusb_get_string_descriptor_ascii(dev_handle, desc_index, data, length);
    }
    uint8_t raw[256] = { 0 };
    int rc = my_libusb_control_transfer(dev_handle,
                                        0x80,
                                        0x06,
                                        (uint16_t)((0x03 << 8) | desc_index),
                                        0x0409,
                                        raw,
                                        sizeof(raw),
                                        1000);
    if(rc < 0)
    {
        return rc;
    }
    if(rc < 2 || length <= 0)
    {
        return LIBUSB_ERROR_IO;
    }
    int chars = (raw[0] - 2) / 2;
    int out_idx = 0;
    for(int i = 0; i < chars && out_idx < length - 1; i++)
    {
        data[out_idx++] = raw[2 + i * 2];
    }
    data[out_idx] = '\0';
    return out_idx;
}

DYLD_INTERPOSE(my_libusb_get_string_descriptor_ascii, libusb_get_string_descriptor_ascii)
static int my_libusb_bulk_transfer(libusb_device_handle *dev_handle,
                                   unsigned char endpoint,
                                   unsigned char *data,
                                   int length,
                                   int *actual_length,
                                   unsigned int timeout)
{
    if(!is_shim_handle(dev_handle))
    {
        return libusb_bulk_transfer(dev_handle, endpoint, data, length, actual_length, timeout);
    }
    pthread_mutex_lock(&g_udc.lock);
    int rc;
    uint32_t got = 0;
    if(endpoint & 0x80)
    {
        rc = shim_rpc_locked(UDC_WIRE_BULK_IN, endpoint, NULL, 0, data, (uint32_t)length, &got, timeout);
    }
    else
    {
        rc = shim_rpc_locked(UDC_WIRE_BULK_OUT, endpoint, data, (uint32_t)length, NULL, 0, NULL, timeout);
        got = (uint32_t)length;
    }
    pthread_mutex_unlock(&g_udc.lock);
    if(actual_length != NULL)
    {
        *actual_length = (rc == LIBUSB_SUCCESS) ? (int)got : 0;
    }
    return rc;
}

DYLD_INTERPOSE(my_libusb_bulk_transfer, libusb_bulk_transfer)

#ifdef __linux__
#undef libusb_get_device_list
#undef libusb_free_device_list
#undef libusb_ref_device
#undef libusb_unref_device
#undef libusb_get_bus_number
#undef libusb_get_device_address
#undef libusb_get_port_numbers
#undef libusb_get_device_speed
#undef libusb_get_device_descriptor
#undef libusb_get_config_descriptor
#undef libusb_get_active_config_descriptor
#undef libusb_free_config_descriptor
#undef libusb_open
#undef libusb_close
#undef libusb_get_configuration
#undef libusb_set_configuration
#undef libusb_claim_interface
#undef libusb_release_interface
#undef libusb_set_interface_alt_setting
#undef libusb_reset_device
#undef libusb_control_transfer
#undef libusb_get_string_descriptor_ascii
#undef libusb_bulk_transfer

__attribute__((visibility("default")))
ssize_t libusb_get_device_list(libusb_context *ctx, libusb_device ***list)
{
    pthread_once(&real_usb_once, resolve_real_usb);
    return my_libusb_get_device_list(ctx, list);
}

__attribute__((visibility("default")))
void libusb_free_device_list(libusb_device **list, int unref_devices)
{
    pthread_once(&real_usb_once, resolve_real_usb);
    my_libusb_free_device_list(list, unref_devices);
}

__attribute__((visibility("default")))
libusb_device * libusb_ref_device(libusb_device *dev)
{
    pthread_once(&real_usb_once, resolve_real_usb);
    return my_libusb_ref_device(dev);
}

__attribute__((visibility("default")))
void libusb_unref_device(libusb_device *dev)
{
    pthread_once(&real_usb_once, resolve_real_usb);
    my_libusb_unref_device(dev);
}

__attribute__((visibility("default")))
uint8_t libusb_get_bus_number(libusb_device *dev)
{
    pthread_once(&real_usb_once, resolve_real_usb);
    return my_libusb_get_bus_number(dev);
}

__attribute__((visibility("default")))
uint8_t libusb_get_device_address(libusb_device *dev)
{
    pthread_once(&real_usb_once, resolve_real_usb);
    return my_libusb_get_device_address(dev);
}

__attribute__((visibility("default")))
int libusb_get_port_numbers(libusb_device *dev, uint8_t *ports, int ports_len)
{
    pthread_once(&real_usb_once, resolve_real_usb);
    return my_libusb_get_port_numbers(dev, ports, ports_len);
}

__attribute__((visibility("default")))
int libusb_get_device_speed(libusb_device *dev)
{
    pthread_once(&real_usb_once, resolve_real_usb);
    return my_libusb_get_device_speed(dev);
}

__attribute__((visibility("default")))
int libusb_get_device_descriptor(libusb_device *dev, struct libusb_device_descriptor *desc)
{
    pthread_once(&real_usb_once, resolve_real_usb);
    return my_libusb_get_device_descriptor(dev, desc);
}

__attribute__((visibility("default")))
int libusb_get_config_descriptor(libusb_device *dev, uint8_t config_index, struct libusb_config_descriptor **config)
{
    pthread_once(&real_usb_once, resolve_real_usb);
    return my_libusb_get_config_descriptor(dev, config_index, config);
}

__attribute__((visibility("default")))
int libusb_get_active_config_descriptor(libusb_device *dev, struct libusb_config_descriptor **config)
{
    pthread_once(&real_usb_once, resolve_real_usb);
    return my_libusb_get_active_config_descriptor(dev, config);
}

__attribute__((visibility("default")))
void libusb_free_config_descriptor(struct libusb_config_descriptor *config)
{
    pthread_once(&real_usb_once, resolve_real_usb);
    my_libusb_free_config_descriptor(config);
}

__attribute__((visibility("default")))
int libusb_open(libusb_device *dev, libusb_device_handle **dev_handle)
{
    pthread_once(&real_usb_once, resolve_real_usb);
    return my_libusb_open(dev, dev_handle);
}

__attribute__((visibility("default")))
void libusb_close(libusb_device_handle *dev_handle)
{
    pthread_once(&real_usb_once, resolve_real_usb);
    my_libusb_close(dev_handle);
}

__attribute__((visibility("default")))
int libusb_get_configuration(libusb_device_handle *dev_handle, int *config)
{
    pthread_once(&real_usb_once, resolve_real_usb);
    return my_libusb_get_configuration(dev_handle, config);
}

__attribute__((visibility("default")))
int libusb_set_configuration(libusb_device_handle *dev_handle, int configuration)
{
    pthread_once(&real_usb_once, resolve_real_usb);
    return my_libusb_set_configuration(dev_handle, configuration);
}

__attribute__((visibility("default")))
int libusb_claim_interface(libusb_device_handle *dev_handle, int interface_number)
{
    pthread_once(&real_usb_once, resolve_real_usb);
    return my_libusb_claim_interface(dev_handle, interface_number);
}

__attribute__((visibility("default")))
int libusb_release_interface(libusb_device_handle *dev_handle, int interface_number)
{
    pthread_once(&real_usb_once, resolve_real_usb);
    return my_libusb_release_interface(dev_handle, interface_number);
}

__attribute__((visibility("default")))
int libusb_set_interface_alt_setting(libusb_device_handle *dev_handle, int interface_number, int alternate_setting)
{
    pthread_once(&real_usb_once, resolve_real_usb);
    return my_libusb_set_interface_alt_setting(dev_handle, interface_number, alternate_setting);
}

__attribute__((visibility("default")))
int libusb_reset_device(libusb_device_handle *dev_handle)
{
    pthread_once(&real_usb_once, resolve_real_usb);
    return my_libusb_reset_device(dev_handle);
}

__attribute__((visibility("default")))
int libusb_control_transfer(libusb_device_handle *dev_handle, uint8_t request_type, uint8_t bRequest, uint16_t wValue, uint16_t wIndex, unsigned char *data, uint16_t wLength, unsigned int timeout)
{
    pthread_once(&real_usb_once, resolve_real_usb);
    return my_libusb_control_transfer(dev_handle, request_type, bRequest, wValue, wIndex, data, wLength, timeout);
}

__attribute__((visibility("default")))
int libusb_get_string_descriptor_ascii(libusb_device_handle *dev_handle, uint8_t desc_index, unsigned char *data, int length)
{
    pthread_once(&real_usb_once, resolve_real_usb);
    return my_libusb_get_string_descriptor_ascii(dev_handle, desc_index, data, length);
}

__attribute__((visibility("default")))
int libusb_bulk_transfer(libusb_device_handle *dev_handle, unsigned char endpoint, unsigned char *data, int length, int *actual_length, unsigned int timeout)
{
    pthread_once(&real_usb_once, resolve_real_usb);
    return my_libusb_bulk_transfer(dev_handle, endpoint, data, length, actual_length, timeout);
}

#endif
