/* SPDX-License-Identifier: GPL-2.0 WITH Linux-syscall-note */

#ifndef _UAPI_LINUX_EMEX64_IMG4_H
#define _UAPI_LINUX_EMEX64_IMG4_H

#include <linux/types.h>
#include <linux/ioctl.h>

#define EMEX64_IM4M_DIGEST_SIZE 64

struct emex64_img4_device {
    __u32 chip;
    __u32 board;
    __u64 ecid;
    __u64 epoch;
    __u8 nonce_hash[64];
};

struct emex64_apnonce {
    __u8 bytes[32];
};

#define EMEX64_IM4M_GET_DEVICE _IOR('I', 0x40, struct emex64_img4_device)
#define EMEX64_IM4M_COMMIT_NONCE _IO('I', 0x41)
#define EMEX64_APNONCE_GENERATE _IOR('N', 0x00, struct emex64_apnonce)

#endif /* _UAPI_LINUX_EMEX64_IMG4_H */
