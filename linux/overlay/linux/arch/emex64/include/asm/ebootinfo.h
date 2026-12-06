/* SPDX-License-Identifier: GPL-2.0 */

#ifndef _ASM_EMEX64_EBOOTINFO_H
#define _ASM_EMEX64_EBOOTINFO_H

#include <linux/types.h>

#define EBOOT_INFO_MAGIC        0x4F464E49544F4245ULL
#define EBOOT_INFO_VERSION      2
#define EBOOT_IM4M_DIGEST_SIZE  64

#define EBOOT_IM4M_CURRENT      (1ULL << 0)
#define EBOOT_IM4M_INSTALL      (1ULL << 1)

struct eboot_info {
    u64 magic;
    u64 version;

    /* version 1: im4m boot validation  */
    u8 im4m_digest[EBOOT_IM4M_DIGEST_SIZE];

    /* version 2: im4m restore validation */
    u64 im4m_flags;
    u64 img4_ecid;
    u64 img4_epoch;
    u32 img4_chip;
    u32 img4_board;
    u8 img4_nonce_hash[64];
    u8 install_im4m_digest[EBOOT_IM4M_DIGEST_SIZE];
};

extern struct eboot_info emex64_eboot_info;

#endif /* _ASM_EMEX64_EBOOTINFO_H */
