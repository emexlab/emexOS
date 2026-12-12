/* SPDX-License-Identifier: GPL-2.0 */

#include <linux/console.h>
#include <linux/miscdevice.h>
#include <linux/module.h>
#include <linux/fs.h>
#include <linux/uaccess.h>
#include <linux/spinlock.h>
#include <linux/tty.h>
#include <linux/tty_driver.h>
#include <linux/tty_port.h>
#include <linux/err.h>
#include <linux/cpu.h>
#include <linux/delay.h>
#include <linux/init.h>
#include <linux/initrd.h>
#include <linux/panic.h>
#include <linux/memblock.h>
#include <linux/of_fdt.h>
#include <linux/printk.h>
#include <linux/sched/task.h>
#include <linux/seq_file.h>
#include <linux/start_kernel.h>
#include <linux/string.h>
#include <linux/utsname.h>
#include <linux/tty_flip.h>
#include <linux/input.h>
#include <linux/slab.h>
#include <linux/io.h>
#include <linux/jiffies.h>
#include <linux/ktime.h>
#include <linux/workqueue.h>
#include <asm/bootinfo.h>
#include <asm/ebootinfo.h>
#include <asm/csr.h>
#include <asm/efi.h>
#include <asm/emex64.h>
#include <asm/sections.h>
#include <asm/setup.h>
#include <asm/pgtable.h>
#include <linux/math.h>
#include <linux/ctype.h>
#include <linux/moduleparam.h>


struct e64_boot_info emex64_boot_info __section(".data") = { 0 };
struct eboot_info emex64_eboot_info __section(".data") = { 0 };
struct emex64_board emex64_board;

asmlinkage void __init setup_boot_info(struct e64_boot_info *info)
{
    struct emex64_board *b = &emex64_board;

    /* validating boot header magic */
    if(info->magic != E64BOOT_INFO_MAGIC)
    {
        b->memory_size = 64 << 20;
        b->cores = 1;
        return;
    }

    /* getting basic information */
    b->memory_size = info->memory_size;
    b->firmware_end = info->firmware_end;

    /* getting framebuffer properties */
    if(info->version >= 3)
    {
        b->fb_base = info->fb_base;
        b->fb_width = info->fb_width;
        b->fb_height = info->fb_height;
        b->gpu_regs = info->gpu_regs;
    }

    /* getting core count */
    if(info->version >= 4 && info->cores > 0)
    {
        b->cores = info->cores;
    }
    else
    {
        b->cores = 1;
    }

    /* getting boot arguments */
    if(info->version >= 5)
    {
        char *cmdline = info->cmdline;
        b->efi_system_table =  info->efi_system_table;
        b->efi_mmap = info->efi_mmap;
        b->efi_mmap_size = info->efi_mmap_size;
        b->efi_mmap_desc_size = info->efi_mmap_desc_size;
        cmdline[E64BOOT_INFO_CMDLINE_SIZE - 1] = 0;
        if(cmdline[0])
        {
            b->cmdline = cmdline;
        }
    }

#ifdef CONFIG_BLK_DEV_INITRD
    if(info->version >= 6)
    {
        phys_initrd_start = info->ramdisk_base;
        phys_initrd_size = info->ramdisk_size;
    }
#endif /* CONFIG_BLK_DEV_INITRD */
}

static void early_uart_write(struct console *con, const char *s, unsigned int n)
{
    for(; n; n--, s++)
    {
        if(*s == '\n')
        {
            while(!(emex64_read(EMEX64_UART + 0x08) & 2));
            emex64_write(EMEX64_UART, '\r');
        }
        while(!(emex64_read(EMEX64_UART + 0x08) & 2));
        emex64_write(EMEX64_UART, (unsigned char)*s);
    }
}

struct console early_uart_console = {
    .name    = "early",
    .write    = early_uart_write,
    .flags    = CON_PRINTBUFFER | CON_ENABLED,
    .index    = 0,
};

bool emex64_boot_console_used;
bool emex64_display;

static void __init emex64_initrd_reserve(void)
{
#ifdef CONFIG_BLK_DEV_INITRD
    struct emex64_board *b = &emex64_board;
    phys_addr_t base, size;

    if(!phys_initrd_start && !phys_initrd_size)
    {
        pr_info("emex64: no external ramdisk supplied\n");
        return;
    }
    if(!phys_initrd_start || !phys_initrd_size ||
        phys_initrd_start >= b->memory_size ||
        phys_initrd_size > b->memory_size - phys_initrd_start)
    {
        panic("emex64: invalid ramdisk range");
    }
    base = phys_initrd_start & PAGE_MASK;
    size = PAGE_ALIGN(phys_initrd_start + phys_initrd_size) - base;
    if(!memblock_is_region_memory(base, size) || memblock_is_region_reserved(base, size))
    {
        panic("emex64: ramdisk outside RAM or overlaps reserved memory");
    }
    if(memblock_reserve(base, size))
    {
        panic("emex64: cannot reserve ramdisk");
    }
    initrd_start = (unsigned long)__va(phys_initrd_start);
    initrd_end = initrd_start + phys_initrd_size;
    pr_info("emex64: external ramdisk at 0x%llx, size=%llu bytes\n", (unsigned long long)phys_initrd_start, (unsigned long long)phys_initrd_size);
#endif /* CONFIG_BLK_DEV_INITRD */
}

/*
 * Copyright (c) 2000 Apple Computer, Inc. All rights reserved.
 *
 * @APPLE_OSREFERENCE_LICENSE_HEADER_START@
 *
 * This file contains Original Code and/or Modifications of Original Code
 * as defined in and that are subject to the Apple Public Source License
 * Version 2.0 (the 'License'). You may not use this file except in
 * compliance with the License. The rights granted to you under the License
 * may not be used to create, or enable the creation or redistribution of,
 * unlawful or unlicensed copies of an Apple operating system, or to
 * circumvent, violate, or enable the circumvention or violation of, any
 * terms of an Apple operating system software license agreement.
 *
 * Please obtain a copy of the License at
 * http://www.opensource.apple.com/apsl/ and read it before using this file.
 *
 * The Original Code and all software distributed under the License are
 * distributed on an 'AS IS' basis, WITHOUT WARRANTY OF ANY KIND, EITHER
 * EXPRESS OR IMPLIED, AND APPLE HEREBY DISCLAIMS ALL SUCH WARRANTIES,
 * INCLUDING WITHOUT LIMITATION, ANY WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE, QUIET ENJOYMENT OR NON-INFRINGEMENT.
 * Please see the License for the specific language governing rights and
 * limitations under the License.
 *
 * @APPLE_OSREFERENCE_LICENSE_HEADER_END@
 */
/*
 * @OSF_COPYRIGHT@
 */
/*
 * ISO Latin-1 Font
 *
 * Copyright (c) 2000
 * Ka-Ping Yee <ping@lfw.org>
 *
 * This font may be freely used for any purpose.
 */
/*
 * adjusted 'A' 'V' to improve their dense appearance (ie. lightened)
 * adjusted 'i' 'l' to improve their flow within a word (ie. widened)
 * adjusted 'E' 'F' '#'
 * Source: https://github.com/emexlab/eBoot/blob/main/src/iso_font.c
 */
static const u8 iso_font[256][16] = {
    [33] = { 0x00, 0x00, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x00, 0x18, 0x18, 0x00, 0x00, 0x00, 0x00 },
    [34] = { 0x00, 0x00, 0x6c, 0x6c, 0x36, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
    [35] = { 0x00, 0x00, 0x00, 0x36, 0x36, 0x7f, 0x36, 0x36, 0x7f, 0x36, 0x36, 0x00, 0x00, 0x00, 0x00, 0x00 },
    [36] = { 0x00, 0x08, 0x08, 0x3e, 0x6b, 0x0b, 0x0b, 0x3e, 0x68, 0x68, 0x6b, 0x3e, 0x08, 0x08, 0x00, 0x00 },
    [37] = { 0x00, 0x00, 0x00, 0x33, 0x13, 0x18, 0x08, 0x0c, 0x04, 0x06, 0x32, 0x33, 0x00, 0x00, 0x00, 0x00 },
    [38] = { 0x00, 0x00, 0x1c, 0x36, 0x36, 0x1c, 0x6c, 0x3e, 0x33, 0x33, 0x7b, 0xce, 0x00, 0x00, 0x00, 0x00 },
    [39] = { 0x00, 0x00, 0x18, 0x18, 0x0c, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
    [40] = { 0x00, 0x00, 0x30, 0x18, 0x18, 0x0c, 0x0c, 0x0c, 0x0c, 0x0c, 0x18, 0x18, 0x30, 0x00, 0x00, 0x00 },
    [41] = { 0x00, 0x00, 0x0c, 0x18, 0x18, 0x30, 0x30, 0x30, 0x30, 0x30, 0x18, 0x18, 0x0c, 0x00, 0x00, 0x00 },
    [42] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x36, 0x1c, 0x7f, 0x1c, 0x36, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
    [43] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x18, 0x18, 0x7e, 0x18, 0x18, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
    [44] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x18, 0x18, 0x0c, 0x00, 0x00, 0x00 },
    [45] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x7e, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
    [46] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x18, 0x18, 0x00, 0x00, 0x00, 0x00 },
    [47] = { 0x00, 0x00, 0x60, 0x20, 0x30, 0x10, 0x18, 0x08, 0x0c, 0x04, 0x06, 0x02, 0x03, 0x00, 0x00, 0x00 },
    [48] = { 0x00, 0x00, 0x3e, 0x63, 0x63, 0x63, 0x6b, 0x6b, 0x63, 0x63, 0x63, 0x3e, 0x00, 0x00, 0x00, 0x00 },
    [49] = { 0x00, 0x00, 0x18, 0x1e, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x00, 0x00, 0x00, 0x00 },
    [50] = { 0x00, 0x00, 0x3e, 0x63, 0x60, 0x60, 0x30, 0x18, 0x0c, 0x06, 0x03, 0x7f, 0x00, 0x00, 0x00, 0x00 },
    [51] = { 0x00, 0x00, 0x3e, 0x63, 0x60, 0x60, 0x3c, 0x60, 0x60, 0x60, 0x63, 0x3e, 0x00, 0x00, 0x00, 0x00 },
    [52] = { 0x00, 0x00, 0x30, 0x38, 0x3c, 0x36, 0x33, 0x7f, 0x30, 0x30, 0x30, 0x30, 0x00, 0x00, 0x00, 0x00 },
    [53] = { 0x00, 0x00, 0x7f, 0x03, 0x03, 0x3f, 0x60, 0x60, 0x60, 0x60, 0x63, 0x3e, 0x00, 0x00, 0x00, 0x00 },
    [54] = { 0x00, 0x00, 0x3c, 0x06, 0x03, 0x03, 0x3f, 0x63, 0x63, 0x63, 0x63, 0x3e, 0x00, 0x00, 0x00, 0x00 },
    [55] = { 0x00, 0x00, 0x7f, 0x60, 0x30, 0x30, 0x18, 0x18, 0x18, 0x0c, 0x0c, 0x0c, 0x00, 0x00, 0x00, 0x00 },
    [56] = { 0x00, 0x00, 0x3e, 0x63, 0x63, 0x63, 0x3e, 0x63, 0x63, 0x63, 0x63, 0x3e, 0x00, 0x00, 0x00, 0x00 },
    [57] = { 0x00, 0x00, 0x3e, 0x63, 0x63, 0x63, 0x7e, 0x60, 0x60, 0x60, 0x30, 0x1e, 0x00, 0x00, 0x00, 0x00 },
    [58] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x18, 0x18, 0x00, 0x00, 0x00, 0x18, 0x18, 0x00, 0x00, 0x00, 0x00 },
    [59] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x18, 0x18, 0x00, 0x00, 0x00, 0x18, 0x18, 0x0c, 0x00, 0x00, 0x00 },
    [60] = { 0x00, 0x00, 0x60, 0x30, 0x18, 0x0c, 0x06, 0x06, 0x0c, 0x18, 0x30, 0x60, 0x00, 0x00, 0x00, 0x00 },
    [61] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x7e, 0x00, 0x00, 0x7e, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
    [62] = { 0x00, 0x00, 0x06, 0x0c, 0x18, 0x30, 0x60, 0x60, 0x30, 0x18, 0x0c, 0x06, 0x00, 0x00, 0x00, 0x00 },
    [63] = { 0x00, 0x00, 0x3e, 0x63, 0x60, 0x30, 0x30, 0x18, 0x18, 0x00, 0x18, 0x18, 0x00, 0x00, 0x00, 0x00 },
    [64] = { 0x00, 0x00, 0x3c, 0x66, 0x73, 0x7b, 0x6b, 0x6b, 0x7b, 0x33, 0x06, 0x3c, 0x00, 0x00, 0x00, 0x00 },
    [65] = { 0x00, 0x00, 0x3e, 0x63, 0x63, 0x63, 0x7f, 0x63, 0x63, 0x63, 0x63, 0x63, 0x00, 0x00, 0x00, 0x00 },
    [66] = { 0x00, 0x00, 0x3f, 0x63, 0x63, 0x63, 0x3f, 0x63, 0x63, 0x63, 0x63, 0x3f, 0x00, 0x00, 0x00, 0x00 },
    [67] = { 0x00, 0x00, 0x3c, 0x66, 0x03, 0x03, 0x03, 0x03, 0x03, 0x03, 0x66, 0x3c, 0x00, 0x00, 0x00, 0x00 },
    [68] = { 0x00, 0x00, 0x1f, 0x33, 0x63, 0x63, 0x63, 0x63, 0x63, 0x63, 0x33, 0x1f, 0x00, 0x00, 0x00, 0x00 },
    [69] = { 0x00, 0x00, 0x7f, 0x03, 0x03, 0x03, 0x3f, 0x03, 0x03, 0x03, 0x03, 0x7f, 0x00, 0x00, 0x00, 0x00 },
    [70] = { 0x00, 0x00, 0x7f, 0x03, 0x03, 0x03, 0x3f, 0x03, 0x03, 0x03, 0x03, 0x03, 0x00, 0x00, 0x00, 0x00 },
    [71] = { 0x00, 0x00, 0x3c, 0x66, 0x03, 0x03, 0x03, 0x73, 0x63, 0x63, 0x66, 0x7c, 0x00, 0x00, 0x00, 0x00 },
    [72] = { 0x00, 0x00, 0x63, 0x63, 0x63, 0x63, 0x7f, 0x63, 0x63, 0x63, 0x63, 0x63, 0x00, 0x00, 0x00, 0x00 },
    [73] = { 0x00, 0x00, 0x3c, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x3c, 0x00, 0x00, 0x00, 0x00 },
    [74] = { 0x00, 0x00, 0x30, 0x30, 0x30, 0x30, 0x30, 0x30, 0x30, 0x30, 0x33, 0x1e, 0x00, 0x00, 0x00, 0x00 },
    [75] = { 0x00, 0x00, 0x63, 0x33, 0x1b, 0x0f, 0x07, 0x07, 0x0f, 0x1b, 0x33, 0x63, 0x00, 0x00, 0x00, 0x00 },
    [76] = { 0x00, 0x00, 0x03, 0x03, 0x03, 0x03, 0x03, 0x03, 0x03, 0x03, 0x03, 0x7f, 0x00, 0x00, 0x00, 0x00 },
    [77] = { 0x00, 0x00, 0x63, 0x63, 0x77, 0x7f, 0x7f, 0x6b, 0x6b, 0x63, 0x63, 0x63, 0x00, 0x00, 0x00, 0x00 },
    [78] = { 0x00, 0x00, 0x63, 0x63, 0x67, 0x6f, 0x6f, 0x7b, 0x7b, 0x73, 0x63, 0x63, 0x00, 0x00, 0x00, 0x00 },
    [79] = { 0x00, 0x00, 0x3e, 0x63, 0x63, 0x63, 0x63, 0x63, 0x63, 0x63, 0x63, 0x3e, 0x00, 0x00, 0x00, 0x00 },
    [80] = { 0x00, 0x00, 0x3f, 0x63, 0x63, 0x63, 0x63, 0x3f, 0x03, 0x03, 0x03, 0x03, 0x00, 0x00, 0x00, 0x00 },
    [81] = { 0x00, 0x00, 0x3e, 0x63, 0x63, 0x63, 0x63, 0x63, 0x63, 0x6f, 0x7b, 0x3e, 0x30, 0x60, 0x00, 0x00 },
    [82] = { 0x00, 0x00, 0x3f, 0x63, 0x63, 0x63, 0x63, 0x3f, 0x1b, 0x33, 0x63, 0x63, 0x00, 0x00, 0x00, 0x00 },
    [83] = { 0x00, 0x00, 0x3e, 0x63, 0x03, 0x03, 0x0e, 0x38, 0x60, 0x60, 0x63, 0x3e, 0x00, 0x00, 0x00, 0x00 },
    [84] = { 0x00, 0x00, 0x7e, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x00, 0x00, 0x00, 0x00 },
    [85] = { 0x00, 0x00, 0x63, 0x63, 0x63, 0x63, 0x63, 0x63, 0x63, 0x63, 0x63, 0x3e, 0x00, 0x00, 0x00, 0x00 },
    [86] = { 0x00, 0x00, 0x63, 0x63, 0x63, 0x63, 0x63, 0x36, 0x36, 0x1c, 0x1c, 0x08, 0x00, 0x00, 0x00, 0x00 },
    [87] = { 0x00, 0x00, 0x63, 0x63, 0x6b, 0x6b, 0x6b, 0x6b, 0x7f, 0x36, 0x36, 0x36, 0x00, 0x00, 0x00, 0x00 },
    [88] = { 0x00, 0x00, 0x63, 0x63, 0x36, 0x36, 0x1c, 0x1c, 0x36, 0x36, 0x63, 0x63, 0x00, 0x00, 0x00, 0x00 },
    [89] = { 0x00, 0x00, 0xc3, 0xc3, 0x66, 0x66, 0x3c, 0x3c, 0x18, 0x18, 0x18, 0x18, 0x00, 0x00, 0x00, 0x00 },
    [90] = { 0x00, 0x00, 0x7f, 0x30, 0x30, 0x18, 0x18, 0x0c, 0x0c, 0x06, 0x06, 0x7f, 0x00, 0x00, 0x00, 0x00 },
    [91] = { 0x00, 0x00, 0x3c, 0x0c, 0x0c, 0x0c, 0x0c, 0x0c, 0x0c, 0x0c, 0x0c, 0x3c, 0x00, 0x00, 0x00, 0x00 },
    [92] = { 0x00, 0x00, 0x03, 0x02, 0x06, 0x04, 0x0c, 0x08, 0x18, 0x10, 0x30, 0x20, 0x60, 0x00, 0x00, 0x00 },
    [93] = { 0x00, 0x00, 0x3c, 0x30, 0x30, 0x30, 0x30, 0x30, 0x30, 0x30, 0x30, 0x3c, 0x00, 0x00, 0x00, 0x00 },
    [94] = { 0x00, 0x08, 0x1c, 0x36, 0x63, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
    [95] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xff, 0x00, 0x00 },
    [96] = { 0x00, 0x00, 0x0c, 0x0c, 0x18, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
    [97] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x3e, 0x60, 0x7e, 0x63, 0x63, 0x73, 0x6e, 0x00, 0x00, 0x00, 0x00 },
    [98] = { 0x00, 0x00, 0x03, 0x03, 0x03, 0x3b, 0x67, 0x63, 0x63, 0x63, 0x67, 0x3b, 0x00, 0x00, 0x00, 0x00 },
    [99] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x3e, 0x63, 0x03, 0x03, 0x03, 0x63, 0x3e, 0x00, 0x00, 0x00, 0x00 },
    [100] = { 0x00, 0x00, 0x60, 0x60, 0x60, 0x6e, 0x73, 0x63, 0x63, 0x63, 0x73, 0x6e, 0x00, 0x00, 0x00, 0x00 },
    [101] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x3e, 0x63, 0x63, 0x7f, 0x03, 0x63, 0x3e, 0x00, 0x00, 0x00, 0x00 },
    [102] = { 0x00, 0x00, 0x3c, 0x66, 0x06, 0x1f, 0x06, 0x06, 0x06, 0x06, 0x06, 0x06, 0x00, 0x00, 0x00, 0x00 },
    [103] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x6e, 0x73, 0x63, 0x63, 0x63, 0x73, 0x6e, 0x60, 0x63, 0x3e, 0x00 },
    [104] = { 0x00, 0x00, 0x03, 0x03, 0x03, 0x3b, 0x67, 0x63, 0x63, 0x63, 0x63, 0x63, 0x00, 0x00, 0x00, 0x00 },
    [105] = { 0x00, 0x00, 0x0c, 0x0c, 0x00, 0x0c, 0x0c, 0x0c, 0x0c, 0x0c, 0x0c, 0x38, 0x00, 0x00, 0x00, 0x00 },
    [106] = { 0x00, 0x00, 0x30, 0x30, 0x00, 0x30, 0x30, 0x30, 0x30, 0x30, 0x30, 0x30, 0x30, 0x33, 0x1e, 0x00 },
    [107] = { 0x00, 0x00, 0x03, 0x03, 0x03, 0x63, 0x33, 0x1b, 0x0f, 0x1f, 0x33, 0x63, 0x00, 0x00, 0x00, 0x00 },
    [108] = { 0x00, 0x00, 0x0c, 0x0c, 0x0c, 0x0c, 0x0c, 0x0c, 0x0c, 0x0c, 0x0c, 0x38, 0x00, 0x00, 0x00, 0x00 },
    [109] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x35, 0x6b, 0x6b, 0x6b, 0x6b, 0x6b, 0x6b, 0x00, 0x00, 0x00, 0x00 },
    [110] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x3b, 0x67, 0x63, 0x63, 0x63, 0x63, 0x63, 0x00, 0x00, 0x00, 0x00 },
    [111] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x3e, 0x63, 0x63, 0x63, 0x63, 0x63, 0x3e, 0x00, 0x00, 0x00, 0x00 },
    [112] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x3b, 0x67, 0x63, 0x63, 0x63, 0x67, 0x3b, 0x03, 0x03, 0x03, 0x00 },
    [113] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x6e, 0x73, 0x63, 0x63, 0x63, 0x73, 0x6e, 0x60, 0xe0, 0x60, 0x00 },
    [114] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x3b, 0x67, 0x03, 0x03, 0x03, 0x03, 0x03, 0x00, 0x00, 0x00, 0x00 },
    [115] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x3e, 0x63, 0x0e, 0x38, 0x60, 0x63, 0x3e, 0x00, 0x00, 0x00, 0x00 },
    [116] = { 0x00, 0x00, 0x00, 0x0c, 0x0c, 0x3e, 0x0c, 0x0c, 0x0c, 0x0c, 0x0c, 0x38, 0x00, 0x00, 0x00, 0x00 },
    [117] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x63, 0x63, 0x63, 0x63, 0x63, 0x73, 0x6e, 0x00, 0x00, 0x00, 0x00 },
    [118] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x63, 0x63, 0x36, 0x36, 0x1c, 0x1c, 0x08, 0x00, 0x00, 0x00, 0x00 },
    [119] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x63, 0x6b, 0x6b, 0x6b, 0x3e, 0x36, 0x36, 0x00, 0x00, 0x00, 0x00 },
    [120] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x63, 0x36, 0x1c, 0x1c, 0x1c, 0x36, 0x63, 0x00, 0x00, 0x00, 0x00 },
    [121] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x63, 0x63, 0x36, 0x36, 0x1c, 0x1c, 0x0c, 0x0c, 0x06, 0x03, 0x00 },
    [122] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x7f, 0x60, 0x30, 0x18, 0x0c, 0x06, 0x7f, 0x00, 0x00, 0x00, 0x00 },
    [123] = { 0x00, 0x00, 0x70, 0x18, 0x18, 0x18, 0x18, 0x0e, 0x18, 0x18, 0x18, 0x18, 0x70, 0x00, 0x00, 0x00 },
    [124] = { 0x00, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x00, 0x00, 0x00 },
    [125] = { 0x00, 0x00, 0x0e, 0x18, 0x18, 0x18, 0x18, 0x70, 0x18, 0x18, 0x18, 0x18, 0x0e, 0x00, 0x00, 0x00 },
    [126] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x6e, 0x3b, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
    [161] = { 0x00, 0x00, 0x00, 0x00, 0x18, 0x18, 0x00, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x00, 0x00 },
    [162] = { 0x00, 0x00, 0x00, 0x08, 0x08, 0x3e, 0x6b, 0x0b, 0x0b, 0x0b, 0x6b, 0x3e, 0x08, 0x08, 0x00, 0x00 },
    [163] = { 0x00, 0x00, 0x1c, 0x36, 0x06, 0x06, 0x1f, 0x06, 0x06, 0x07, 0x6f, 0x3b, 0x00, 0x00, 0x00, 0x00 },
    [164] = { 0x00, 0x00, 0x00, 0x00, 0x66, 0x3c, 0x66, 0x66, 0x66, 0x3c, 0x66, 0x00, 0x00, 0x00, 0x00, 0x00 },
    [165] = { 0x00, 0x00, 0xc3, 0xc3, 0x66, 0x66, 0x3c, 0x7e, 0x18, 0x7e, 0x18, 0x18, 0x00, 0x00, 0x00, 0x00 },
    [166] = { 0x00, 0x00, 0x18, 0x18, 0x18, 0x18, 0x00, 0x00, 0x18, 0x18, 0x18, 0x18, 0x00, 0x00, 0x00, 0x00 },
    [167] = { 0x00, 0x3c, 0x66, 0x0c, 0x1e, 0x33, 0x63, 0x66, 0x3c, 0x18, 0x33, 0x1e, 0x00, 0x00, 0x00, 0x00 },
    [168] = { 0x00, 0x00, 0x36, 0x36, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
    [169] = { 0x00, 0x00, 0x3c, 0x42, 0x99, 0xa5, 0x85, 0xa5, 0x99, 0x42, 0x3c, 0x00, 0x00, 0x00, 0x00, 0x00 },
    [170] = { 0x00, 0x1e, 0x30, 0x3e, 0x33, 0x3b, 0x36, 0x00, 0x3f, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
    [171] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x6c, 0x36, 0x1b, 0x1b, 0x36, 0x6c, 0x00, 0x00, 0x00, 0x00, 0x00 },
    [172] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x7f, 0x60, 0x60, 0x60, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
    [173] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x3c, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
    [174] = { 0x00, 0x00, 0x3c, 0x42, 0x9d, 0xa5, 0x9d, 0xa5, 0xa5, 0x42, 0x3c, 0x00, 0x00, 0x00, 0x00, 0x00 },
    [175] = { 0x00, 0x7e, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
    [176] = { 0x00, 0x00, 0x1c, 0x36, 0x36, 0x1c, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
    [177] = { 0x00, 0x00, 0x00, 0x00, 0x18, 0x18, 0x7e, 0x18, 0x18, 0x00, 0x7e, 0x00, 0x00, 0x00, 0x00, 0x00 },
    [178] = { 0x00, 0x1e, 0x33, 0x18, 0x0c, 0x06, 0x3f, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
    [179] = { 0x00, 0x1e, 0x33, 0x18, 0x30, 0x33, 0x1e, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
    [180] = { 0x00, 0x30, 0x18, 0x0c, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
    [181] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x66, 0x66, 0x66, 0x66, 0x66, 0x76, 0x6e, 0x06, 0x06, 0x03, 0x00 },
    [182] = { 0x00, 0x00, 0x7e, 0x2f, 0x2f, 0x2f, 0x2e, 0x28, 0x28, 0x28, 0x28, 0x28, 0x00, 0x00, 0x00, 0x00 },
    [183] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x18, 0x18, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
    [184] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x18, 0x30, 0x1e, 0x00 },
    [185] = { 0x00, 0x0c, 0x0e, 0x0c, 0x0c, 0x0c, 0x1e, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
    [186] = { 0x00, 0x1e, 0x33, 0x33, 0x33, 0x33, 0x1e, 0x00, 0x3f, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
    [187] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x1b, 0x36, 0x6c, 0x6c, 0x36, 0x1b, 0x00, 0x00, 0x00, 0x00, 0x00 },
    [188] = { 0x00, 0x10, 0x1c, 0x18, 0x18, 0x18, 0x00, 0x7f, 0x00, 0x18, 0x1c, 0x1a, 0x3e, 0x18, 0x00, 0x00 },
    [189] = { 0x00, 0x10, 0x1c, 0x18, 0x18, 0x18, 0x00, 0x7f, 0x00, 0x1c, 0x36, 0x18, 0x0c, 0x3e, 0x00, 0x00 },
    [190] = { 0x00, 0x1c, 0x36, 0x18, 0x36, 0x1c, 0x00, 0x7f, 0x00, 0x18, 0x1c, 0x1a, 0x3e, 0x18, 0x00, 0x00 },
    [191] = { 0x00, 0x00, 0x00, 0x00, 0x0c, 0x0c, 0x00, 0x0c, 0x0c, 0x06, 0x06, 0x03, 0x63, 0x3e, 0x00, 0x00 },
    [192] = { 0x0c, 0x18, 0x3e, 0x63, 0x63, 0x63, 0x7f, 0x63, 0x63, 0x63, 0x63, 0x63, 0x00, 0x00, 0x00, 0x00 },
    [193] = { 0x18, 0x0c, 0x3e, 0x63, 0x63, 0x63, 0x7f, 0x63, 0x63, 0x63, 0x63, 0x63, 0x00, 0x00, 0x00, 0x00 },
    [194] = { 0x08, 0x14, 0x3e, 0x63, 0x63, 0x63, 0x7f, 0x63, 0x63, 0x63, 0x63, 0x63, 0x00, 0x00, 0x00, 0x00 },
    [195] = { 0x6e, 0x3b, 0x3e, 0x63, 0x63, 0x63, 0x7f, 0x63, 0x63, 0x63, 0x63, 0x63, 0x00, 0x00, 0x00, 0x00 },
    [196] = { 0x36, 0x00, 0x3e, 0x63, 0x63, 0x63, 0x7f, 0x63, 0x63, 0x63, 0x63, 0x63, 0x00, 0x00, 0x00, 0x00 },
    [197] = { 0x1c, 0x36, 0x3e, 0x63, 0x63, 0x63, 0x7f, 0x63, 0x63, 0x63, 0x63, 0x63, 0x00, 0x00, 0x00, 0x00 },
    [198] = { 0x00, 0x00, 0xfe, 0x33, 0x33, 0x33, 0xff, 0x33, 0x33, 0x33, 0x33, 0xf3, 0x00, 0x00, 0x00, 0x00 },
    [199] = { 0x00, 0x00, 0x3c, 0x66, 0x03, 0x03, 0x03, 0x03, 0x03, 0x03, 0x66, 0x3c, 0x18, 0x30, 0x1e, 0x00 },
    [200] = { 0x0c, 0x18, 0x7f, 0x03, 0x03, 0x03, 0x3f, 0x03, 0x03, 0x03, 0x03, 0x7f, 0x00, 0x00, 0x00, 0x00 },
    [201] = { 0x18, 0x0c, 0x7f, 0x03, 0x03, 0x03, 0x3f, 0x03, 0x03, 0x03, 0x03, 0x7f, 0x00, 0x00, 0x00, 0x00 },
    [202] = { 0x08, 0x14, 0x7f, 0x03, 0x03, 0x03, 0x3f, 0x03, 0x03, 0x03, 0x03, 0x7f, 0x00, 0x00, 0x00, 0x00 },
    [203] = { 0x36, 0x00, 0x7f, 0x03, 0x03, 0x03, 0x3f, 0x03, 0x03, 0x03, 0x03, 0x7f, 0x00, 0x00, 0x00, 0x00 },
    [204] = { 0x0c, 0x18, 0x3c, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x3c, 0x00, 0x00, 0x00, 0x00 },
    [205] = { 0x30, 0x18, 0x3c, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x3c, 0x00, 0x00, 0x00, 0x00 },
    [206] = { 0x18, 0x24, 0x3c, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x3c, 0x00, 0x00, 0x00, 0x00 },
    [207] = { 0x66, 0x00, 0x3c, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x3c, 0x00, 0x00, 0x00, 0x00 },
    [208] = { 0x00, 0x00, 0x1e, 0x36, 0x66, 0x66, 0x6f, 0x66, 0x66, 0x66, 0x36, 0x1e, 0x00, 0x00, 0x00, 0x00 },
    [209] = { 0x6e, 0x3b, 0x63, 0x63, 0x67, 0x6f, 0x6f, 0x7b, 0x7b, 0x73, 0x63, 0x63, 0x00, 0x00, 0x00, 0x00 },
    [210] = { 0x06, 0x0c, 0x3e, 0x63, 0x63, 0x63, 0x63, 0x63, 0x63, 0x63, 0x63, 0x3e, 0x00, 0x00, 0x00, 0x00 },
    [211] = { 0x30, 0x18, 0x3e, 0x63, 0x63, 0x63, 0x63, 0x63, 0x63, 0x63, 0x63, 0x3e, 0x00, 0x00, 0x00, 0x00 },
    [212] = { 0x08, 0x14, 0x3e, 0x63, 0x63, 0x63, 0x63, 0x63, 0x63, 0x63, 0x63, 0x3e, 0x00, 0x00, 0x00, 0x00 },
    [213] = { 0x6e, 0x3b, 0x3e, 0x63, 0x63, 0x63, 0x63, 0x63, 0x63, 0x63, 0x63, 0x3e, 0x00, 0x00, 0x00, 0x00 },
    [214] = { 0x36, 0x00, 0x3e, 0x63, 0x63, 0x63, 0x63, 0x63, 0x63, 0x63, 0x63, 0x3e, 0x00, 0x00, 0x00, 0x00 },
    [215] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x66, 0x3c, 0x18, 0x3c, 0x66, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
    [216] = { 0x00, 0x20, 0x3e, 0x73, 0x73, 0x6b, 0x6b, 0x6b, 0x6b, 0x67, 0x67, 0x3e, 0x02, 0x00, 0x00, 0x00 },
    [217] = { 0x0c, 0x18, 0x63, 0x63, 0x63, 0x63, 0x63, 0x63, 0x63, 0x63, 0x63, 0x3e, 0x00, 0x00, 0x00, 0x00 },
    [218] = { 0x18, 0x0c, 0x63, 0x63, 0x63, 0x63, 0x63, 0x63, 0x63, 0x63, 0x63, 0x3e, 0x00, 0x00, 0x00, 0x00 },
    [219] = { 0x08, 0x14, 0x63, 0x63, 0x63, 0x63, 0x63, 0x63, 0x63, 0x63, 0x63, 0x3e, 0x00, 0x00, 0x00, 0x00 },
    [220] = { 0x36, 0x00, 0x63, 0x63, 0x63, 0x63, 0x63, 0x63, 0x63, 0x63, 0x63, 0x3e, 0x00, 0x00, 0x00, 0x00 },
    [221] = { 0x30, 0x18, 0xc3, 0xc3, 0x66, 0x66, 0x3c, 0x3c, 0x18, 0x18, 0x18, 0x18, 0x00, 0x00, 0x00, 0x00 },
    [222] = { 0x00, 0x00, 0x0f, 0x06, 0x3e, 0x66, 0x66, 0x66, 0x66, 0x3e, 0x06, 0x0f, 0x00, 0x00, 0x00, 0x00 },
    [223] = { 0x00, 0x00, 0x1e, 0x33, 0x33, 0x1b, 0x33, 0x63, 0x63, 0x63, 0x63, 0x3b, 0x00, 0x00, 0x00, 0x00 },
    [224] = { 0x00, 0x0c, 0x18, 0x30, 0x00, 0x3e, 0x60, 0x7e, 0x63, 0x63, 0x73, 0x6e, 0x00, 0x00, 0x00, 0x00 },
    [225] = { 0x00, 0x30, 0x18, 0x0c, 0x00, 0x3e, 0x60, 0x7e, 0x63, 0x63, 0x73, 0x6e, 0x00, 0x00, 0x00, 0x00 },
    [226] = { 0x00, 0x08, 0x1c, 0x36, 0x00, 0x3e, 0x60, 0x7e, 0x63, 0x63, 0x73, 0x6e, 0x00, 0x00, 0x00, 0x00 },
    [227] = { 0x00, 0x00, 0x6e, 0x3b, 0x00, 0x3e, 0x60, 0x7e, 0x63, 0x63, 0x73, 0x6e, 0x00, 0x00, 0x00, 0x00 },
    [228] = { 0x00, 0x00, 0x36, 0x36, 0x00, 0x3e, 0x60, 0x7e, 0x63, 0x63, 0x73, 0x6e, 0x00, 0x00, 0x00, 0x00 },
    [229] = { 0x00, 0x1c, 0x36, 0x1c, 0x00, 0x3e, 0x60, 0x7e, 0x63, 0x63, 0x73, 0x6e, 0x00, 0x00, 0x00, 0x00 },
    [230] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x6e, 0xdb, 0xd8, 0xfe, 0x1b, 0xdb, 0x76, 0x00, 0x00, 0x00, 0x00 },
    [231] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x3e, 0x63, 0x03, 0x03, 0x03, 0x63, 0x3e, 0x18, 0x30, 0x1e, 0x00 },
    [232] = { 0x00, 0x0c, 0x18, 0x30, 0x00, 0x3e, 0x63, 0x63, 0x7f, 0x03, 0x63, 0x3e, 0x00, 0x00, 0x00, 0x00 },
    [233] = { 0x00, 0x30, 0x18, 0x0c, 0x00, 0x3e, 0x63, 0x63, 0x7f, 0x03, 0x63, 0x3e, 0x00, 0x00, 0x00, 0x00 },
    [234] = { 0x00, 0x08, 0x1c, 0x36, 0x00, 0x3e, 0x63, 0x63, 0x7f, 0x03, 0x63, 0x3e, 0x00, 0x00, 0x00, 0x00 },
    [235] = { 0x00, 0x00, 0x36, 0x36, 0x00, 0x3e, 0x63, 0x63, 0x7f, 0x03, 0x63, 0x3e, 0x00, 0x00, 0x00, 0x00 },
    [236] = { 0x00, 0x06, 0x0c, 0x18, 0x00, 0x0c, 0x0c, 0x0c, 0x0c, 0x0c, 0x0c, 0x38, 0x00, 0x00, 0x00, 0x00 },
    [237] = { 0x00, 0x18, 0x0c, 0x06, 0x00, 0x0c, 0x0c, 0x0c, 0x0c, 0x0c, 0x0c, 0x38, 0x00, 0x00, 0x00, 0x00 },
    [238] = { 0x00, 0x08, 0x1c, 0x36, 0x00, 0x0c, 0x0c, 0x0c, 0x0c, 0x0c, 0x0c, 0x38, 0x00, 0x00, 0x00, 0x00 },
    [239] = { 0x00, 0x00, 0x36, 0x36, 0x00, 0x0c, 0x0c, 0x0c, 0x0c, 0x0c, 0x0c, 0x38, 0x00, 0x00, 0x00, 0x00 },
    [240] = { 0x00, 0x00, 0x2c, 0x18, 0x34, 0x60, 0x7c, 0x66, 0x66, 0x66, 0x66, 0x3c, 0x00, 0x00, 0x00, 0x00 },
    [241] = { 0x00, 0x00, 0x6e, 0x3b, 0x00, 0x3b, 0x67, 0x63, 0x63, 0x63, 0x63, 0x63, 0x00, 0x00, 0x00, 0x00 },
    [242] = { 0x00, 0x06, 0x0c, 0x18, 0x00, 0x3e, 0x63, 0x63, 0x63, 0x63, 0x63, 0x3e, 0x00, 0x00, 0x00, 0x00 },
    [243] = { 0x00, 0x30, 0x18, 0x0c, 0x00, 0x3e, 0x63, 0x63, 0x63, 0x63, 0x63, 0x3e, 0x00, 0x00, 0x00, 0x00 },
    [244] = { 0x00, 0x08, 0x1c, 0x36, 0x00, 0x3e, 0x63, 0x63, 0x63, 0x63, 0x63, 0x3e, 0x00, 0x00, 0x00, 0x00 },
    [245] = { 0x00, 0x00, 0x6e, 0x3b, 0x00, 0x3e, 0x63, 0x63, 0x63, 0x63, 0x63, 0x3e, 0x00, 0x00, 0x00, 0x00 },
    [246] = { 0x00, 0x00, 0x36, 0x36, 0x00, 0x3e, 0x63, 0x63, 0x63, 0x63, 0x63, 0x3e, 0x00, 0x00, 0x00, 0x00 },
    [247] = { 0x00, 0x00, 0x00, 0x00, 0x18, 0x18, 0x00, 0x7e, 0x00, 0x18, 0x18, 0x00, 0x00, 0x00, 0x00, 0x00 },
    [248] = { 0x00, 0x00, 0x00, 0x00, 0x20, 0x3e, 0x73, 0x6b, 0x6b, 0x6b, 0x67, 0x3e, 0x02, 0x00, 0x00, 0x00 },
    [249] = { 0x00, 0x06, 0x0c, 0x18, 0x00, 0x63, 0x63, 0x63, 0x63, 0x63, 0x73, 0x6e, 0x00, 0x00, 0x00, 0x00 },
    [250] = { 0x00, 0x30, 0x18, 0x0c, 0x00, 0x63, 0x63, 0x63, 0x63, 0x63, 0x73, 0x6e, 0x00, 0x00, 0x00, 0x00 },
    [251] = { 0x00, 0x08, 0x1c, 0x36, 0x00, 0x63, 0x63, 0x63, 0x63, 0x63, 0x73, 0x6e, 0x00, 0x00, 0x00, 0x00 },
    [252] = { 0x00, 0x00, 0x36, 0x36, 0x00, 0x63, 0x63, 0x63, 0x63, 0x63, 0x73, 0x6e, 0x00, 0x00, 0x00, 0x00 },
    [253] = { 0x00, 0x30, 0x18, 0x0c, 0x00, 0x63, 0x63, 0x36, 0x36, 0x1c, 0x1c, 0x0c, 0x0c, 0x06, 0x03, 0x00 },
    [254] = { 0x00, 0x00, 0x0f, 0x06, 0x06, 0x3e, 0x66, 0x66, 0x66, 0x66, 0x66, 0x3e, 0x06, 0x06, 0x0f, 0x00 },
    [255] = { 0x00, 0x00, 0x36, 0x36, 0x00, 0x63, 0x63, 0x36, 0x36, 0x1c, 0x1c, 0x0c, 0x0c, 0x06, 0x03, 0x00 },
};

/* Native eBEC indexed framebuffer console. */
#define EBOOT_GLYPH_W 8UL
#define EBOOT_GLYPH_H 16UL
#define EBOOT_MARGIN 2UL
#define EBOOT_TEXT_COLOR 0xff
#define EBOOT_BI_SCREEN_Y 14
#define EBOOT_BI_FB_STRIDE 18
#define EBOOT_BI_FB_FORMAT 19

static struct {
    volatile u8 *fb;
    u8 *background;
    unsigned long width, height, stride, line, column, rows, cols;
} eboot_screen;

static phys_addr_t eboot_background_pa __initdata;
static DEFINE_RAW_SPINLOCK(eboot_screen_lock);
static bool restore_ui_active;
static bool restore_ui_requested;
static unsigned int restore_ui_scale = 1;

static int __init restore_scale_param(char *arg)
{
    unsigned int scale;
    if(!arg || kstrtouint(arg, 10, &scale) || scale < 1 || scale > 4)
    {
        return -EINVAL;
    }
    restore_ui_scale = scale;
    return 0;
}
early_param("fb_scale", restore_scale_param);

static int __init restore_ui_param(char *arg)
{
    restore_ui_requested = true;
    return 0;
}
early_param("restore-ui", restore_ui_param);

#define EBOOT_GPU_PALETTE 0x1000UL
#define EBOOT_GPU_REGS_SIZE (EBOOT_GPU_PALETTE + 256 * 8)

static const u32 eboot_ansi_rgb[16] = {
    0x000000, 0xaa0000, 0x00aa00, 0xaa5500,
    0x0000aa, 0xaa00aa, 0x00aaaa, 0xaaaaaa,
    0x555555, 0xff5555, 0x55ff55, 0xffff55,
    0x5555ff, 0xff55ff, 0x55ffff, 0xffffff,
};

static u8 eboot_ansi_index[16];
static bool eboot_color_pixel[256];
static bool eboot_colors_ready;

#define RESTORE_GRAY_LEVELS 65U
#define RESTORE_TRACK_LUMA  0x45U
#define RESTORE_BAR_WIDTH   234UL
#define RESTORE_BAR_HEIGHT  6UL

static unsigned int restore_track_luma(void)
{
    return 38U;
}

static unsigned int restore_fill_luma(void)
{
    return 204U;
}

static u8 restore_gray_index[RESTORE_GRAY_LEVELS];
static unsigned int restore_gray_count;
static u8 restore_luma_index[256];
static int eboot_fg = -1;
static bool eboot_bright, eboot_underline, eboot_reverse;
static bool eboot_cursor_enabled = true;
static bool eboot_wrap = true, eboot_pending_wrap;
static bool eboot_app_cursor;
static unsigned long eboot_saved_line, eboot_saved_column;

static u8 eboot_compose(bool text, u8 under)
{
    return under ? (text ? 0 : under) : (text ? EBOOT_TEXT_COLOR : 0);
}

static bool eboot_is_text(u8 pixel, u8 under)
{
    return under ? pixel == 0 : pixel == EBOOT_TEXT_COLOR;
}

static void eboot_scroll(void)
{
    unsigned long top = EBOOT_MARGIN;
    unsigned long bottom = top + eboot_screen.rows * EBOOT_GLYPH_H;

    unsigned long width = eboot_screen.cols * EBOOT_GLYPH_W;
    unsigned long stride = eboot_screen.stride;
    unsigned long bg_stride = eboot_screen.width;

    for(unsigned long y = top; y < bottom - EBOOT_GLYPH_H; y++)
    {
        unsigned long sy = y + EBOOT_GLYPH_H;

        u8 *dst = (u8 *)eboot_screen.fb + y * stride + EBOOT_MARGIN;
        const u8 *src = (const u8 *)eboot_screen.fb + sy * stride + EBOOT_MARGIN;
        const u8 *bg_dst = eboot_screen.background + y * bg_stride + EBOOT_MARGIN;
        const u8 *bg_src = eboot_screen.background + sy * bg_stride + EBOOT_MARGIN;

        /*
         * Fast path: identical backgrounds require
         * no recompositing.
         */
        if(memcmp(bg_dst, bg_src, width) == 0)
        {
            memmove(dst, src, width);
            continue;
        }

        for(unsigned long x = 0; x < width; x++)
        {
            u8 pixel = src[x];

            if(eboot_color_pixel[pixel])
            {
                dst[x] = pixel;
            }
            else
            {
                dst[x] = eboot_compose(eboot_is_text(pixel, bg_src[x]), bg_dst[x]);
            }
        }
    }

    for(unsigned long y = bottom - EBOOT_GLYPH_H;
        y < bottom; y++)
    {
        memcpy((u8 *)eboot_screen.fb + y * stride + EBOOT_MARGIN, eboot_screen.background + y * bg_stride + EBOOT_MARGIN, width);
    }
}

static void eboot_draw_glyph(u8 c, unsigned long x, unsigned long y)
{
    unsigned long row, col;
    const u8 *glyph = iso_font[c];
    int fg = eboot_fg;

    if(eboot_bright && fg >= 0 && fg < 8)
        fg += 8;

    for(row = 0; row < EBOOT_GLYPH_H; row++)
    {
        volatile u8 *dst = eboot_screen.fb + (y + row) * eboot_screen.stride;
        const u8 *under = eboot_screen.background + (y + row) * eboot_screen.width;
        for(col = 0; col < EBOOT_GLYPH_W; col++)
        {
            bool text = (glyph[row] >> col) & 1;

            if(eboot_underline && row == EBOOT_GLYPH_H - 2)
                text = true;
            if(eboot_reverse)
                text = !text;

            if(text && eboot_colors_ready && fg >= 0)
                dst[x + col] = eboot_ansi_index[fg];
            else
                dst[x + col] = eboot_compose(text, under[x + col]);
        }
    }
}

/* Erase cells by restoring the inherited background, never the logo itself. */
static void eboot_erase(unsigned long line, unsigned long first,
                        unsigned long end)
{
    unsigned long x = EBOOT_MARGIN + first * EBOOT_GLYPH_W;
    unsigned long y = EBOOT_MARGIN + line * EBOOT_GLYPH_H;
    unsigned long bytes = (end - first) * EBOOT_GLYPH_W;

    for(unsigned long r = 0; r < EBOOT_GLYPH_H; r++)
        memcpy((u8 *)eboot_screen.fb + (y + r) * eboot_screen.stride + x,
               eboot_screen.background + (y + r) * eboot_screen.width + x,
               bytes);
}

static void eboot_index(void)
{
    eboot_pending_wrap = false;
    if(eboot_screen.line + 1 >= eboot_screen.rows)
        eboot_scroll();
    else
        eboot_screen.line++;
}

static void eboot_newline(void)
{
    eboot_screen.column = 0;
    eboot_index();
}

/* CSI and control strings may span arbitrary write boundaries. */
enum { EBOOT_GROUND, EBOOT_ESC, EBOOT_CSI, EBOOT_OSC,
       EBOOT_STRING, EBOOT_STRING_ESC, EBOOT_ESC_INTERMEDIATE };
static unsigned int eboot_ansi_state, eboot_string_state;
static unsigned int eboot_ansi_args[16];
static unsigned int eboot_ansi_count;
static bool eboot_ansi_invalid, eboot_ansi_private;

static void eboot_sgr(unsigned int arg)
{
    if(arg == 0)
    {
        eboot_fg = -1;
        eboot_bright = eboot_underline = eboot_reverse = false;
    }
    else if(arg == 1) eboot_bright = true;
    else if(arg == 4) eboot_underline = true;
    else if(arg == 7) eboot_reverse = true;
    else if(arg == 22) eboot_bright = false;
    else if(arg == 24) eboot_underline = false;
    else if(arg == 27) eboot_reverse = false;
    else if(arg == 39) eboot_fg = -1;
    else if(arg >= 30 && arg <= 37) eboot_fg = arg - 30;
    else if(arg >= 90 && arg <= 97) eboot_fg = arg - 90 + 8;
}

static void eboot_save_cursor(void)
{
    eboot_saved_line = eboot_screen.line;
    eboot_saved_column = eboot_screen.column;
}

static void eboot_restore_cursor(void)
{
    eboot_screen.line = min(eboot_saved_line, eboot_screen.rows - 1);
    eboot_screen.column = min(eboot_saved_column, eboot_screen.cols - 1);
    eboot_pending_wrap = false;
}

static void eboot_shift_chars(unsigned long n,
                              bool right)
{
    unsigned long col = eboot_screen.column;
    unsigned long width = (eboot_screen.cols - col) * EBOOT_GLYPH_W;
    unsigned long delta = min(n, eboot_screen.cols - col) * EBOOT_GLYPH_W;
    unsigned long x = EBOOT_MARGIN + col * EBOOT_GLYPH_W;
    unsigned long y = EBOOT_MARGIN + eboot_screen.line * EBOOT_GLYPH_H;

    for(unsigned long r = 0; r < EBOOT_GLYPH_H; r++)
    {
        u8 *dst = (u8 *)eboot_screen.fb + (y + r) * eboot_screen.stride + x;
        const u8 *bg = eboot_screen.background + (y + r) * eboot_screen.width + x;
        unsigned long src_off = right ? 0 : delta;
        unsigned long dst_off = right ? delta : 0;
        unsigned long len = width - delta;

        if(!memcmp(bg + src_off, bg + dst_off, len))
        {
            memmove(dst + dst_off, dst + src_off, len);
        }
        else
        {
            for(unsigned long i = 0; i < len; i++)
            {
                unsigned long k = right ? len - 1 - i : i;
                u8 pixel = dst[src_off + k];
                dst[dst_off + k] = eboot_color_pixel[pixel] ? pixel : eboot_compose(eboot_is_text(pixel, bg[src_off + k]), bg[dst_off + k]);
            }
        }
        if(right)
        {
            memcpy(dst, bg, delta);
        }
        else
        {
            memcpy(dst + len, bg + len, delta);
        }
    }
}

static void eboot_csi(u8 c)
{
    unsigned long p = eboot_ansi_args[0];
    unsigned long n = p ? p : 1;
    unsigned long row = eboot_screen.line, col = eboot_screen.column;
    unsigned long rows = eboot_screen.rows, cols = eboot_screen.cols;

    if(eboot_ansi_private)
    {
        if(c == 'h' || c == 'l')
        {
            for(unsigned int i = 0; i <= eboot_ansi_count; i++)
            {
                switch(eboot_ansi_args[i])
                {
                    case 1: WRITE_ONCE(eboot_app_cursor, c == 'h'); break;
                    case 7: eboot_wrap = c == 'h'; eboot_pending_wrap = false; break;
                    case 25: eboot_cursor_enabled = c == 'h'; break;
                }
            }
        }
        return;
    }
    if(c == 'm')
    {
        for(unsigned int i = 0; i <= eboot_ansi_count; i++)
        {
            unsigned int arg = eboot_ansi_args[i];
            if(arg == 38 || arg == 48 || arg == 58)
            {
                if(i + 2 <= eboot_ansi_count && eboot_ansi_args[i + 1] == 5)
                {
                    if(arg == 38 && eboot_ansi_args[i + 2] < 16)
                        eboot_fg = eboot_ansi_args[i + 2];
                    i += 2;
                }
                else if(i + 4 <= eboot_ansi_count && eboot_ansi_args[i + 1] == 2)
                    i += 4;
                else
                    break;
            }
            else
                eboot_sgr(arg);
        }
        return;
    }
    eboot_pending_wrap = false;
    switch(c)
    {
        case 'A': eboot_screen.line = row - min(row, n); break;
        case 'B': case 'e': eboot_screen.line = min(row + n, rows - 1); break;
        case 'C': case 'a': eboot_screen.column = min(col + n, cols - 1); break;
        case 'D': eboot_screen.column = col - min(col, n); break;
        case 'E': eboot_screen.line = min(row + n, rows - 1); eboot_screen.column = 0; break;
        case 'F': eboot_screen.line = row - min(row, n); eboot_screen.column = 0; break;
        case 'G': case '`': eboot_screen.column = min(n - 1, cols - 1); break;
        case 'd': eboot_screen.line = min(n - 1, rows - 1); break;
        case 'H': case 'f':
            eboot_screen.line = min(n - 1, rows - 1);
            n = eboot_ansi_args[1] ? eboot_ansi_args[1] : 1;
            eboot_screen.column = min(n - 1, cols - 1);
            break;
        case 'K':
            if(p == 0) eboot_erase(row, col, cols);
            else if(p == 1) eboot_erase(row, 0, col + 1);
            else if(p == 2) eboot_erase(row, 0, cols);
            break;
        case 'J':
            if(p == 0)
            {
                eboot_erase(row, col, cols);
                for(unsigned long r = row + 1; r < rows; r++) eboot_erase(r, 0, cols);
            }
            else if(p == 1)
            {
                for(unsigned long r = 0; r < row; r++) eboot_erase(r, 0, cols);
                eboot_erase(row, 0, col + 1);
            }
            else if(p == 2)
                for(unsigned long r = 0; r < rows; r++) eboot_erase(r, 0, cols);
            break;
        case 'X': eboot_erase(row, col, min(col + n, cols)); break;
        case '@': eboot_shift_chars(n, true); break;
        case 'P': eboot_shift_chars(n, false); break;
        case 'S':
            for(unsigned long i = 0; i < min(n, rows); i++) eboot_scroll();
            break;
        case 's': eboot_save_cursor(); break;
        case 'u': eboot_restore_cursor(); break;
    }
}

static bool eboot_ansi_feed(u8 c)
{
    if(c == 0x18 || c == 0x1a)
    {
        eboot_ansi_state = EBOOT_GROUND;
        return true;
    }
    if(eboot_ansi_state == EBOOT_STRING_ESC)
    {
        if(c == '\\' || (c == 7 && eboot_string_state == EBOOT_OSC))
            eboot_ansi_state = EBOOT_GROUND;
        else if(c != 0x1b)
            eboot_ansi_state = eboot_string_state;
        return true;
    }
    if(eboot_ansi_state == EBOOT_OSC || eboot_ansi_state == EBOOT_STRING)
    {
        if(c == 7 && eboot_ansi_state == EBOOT_OSC)
            eboot_ansi_state = EBOOT_GROUND;
        else if(c == 0x1b)
        {
            eboot_string_state = eboot_ansi_state;
            eboot_ansi_state = EBOOT_STRING_ESC;
        }
        return true;
    }
    if(c == 0x1b)
    {
        eboot_ansi_state = EBOOT_ESC;
        return true;
    }
    if(eboot_ansi_state == EBOOT_GROUND)
        return false;
    if(c < 0x20)
        return false;
    if(eboot_ansi_state == EBOOT_ESC_INTERMEDIATE)
    {
        if(c >= 0x30 && c <= 0x7e) eboot_ansi_state = EBOOT_GROUND;
        return true;
    }
    if(eboot_ansi_state == EBOOT_ESC)
    {
        eboot_ansi_state = EBOOT_GROUND;
        switch(c)
        {
            case '[':
                eboot_ansi_state = EBOOT_CSI;
                eboot_ansi_count = 0;
                eboot_ansi_invalid = eboot_ansi_private = false;
                memset(eboot_ansi_args, 0, sizeof(eboot_ansi_args));
                break;
            case ']': eboot_ansi_state = EBOOT_OSC; break;
            case 'P': case 'X': case '^': case '_': eboot_ansi_state = EBOOT_STRING; break;
            case '7': eboot_save_cursor(); break;
            case '8': eboot_restore_cursor(); break;
            case 'D': eboot_index(); break;
            case 'E': eboot_newline(); break;
            case 'c':
                eboot_sgr(0);
                eboot_cursor_enabled = eboot_wrap = true;
                WRITE_ONCE(eboot_app_cursor, false);
                eboot_pending_wrap = false;
                eboot_screen.line = eboot_screen.column = 0;
                for(unsigned long r = 0; r < eboot_screen.rows; r++)
                    eboot_erase(r, 0, eboot_screen.cols);
                break;
            default:
                if(c >= 0x20 && c <= 0x2f) eboot_ansi_state = EBOOT_ESC_INTERMEDIATE;
                break;
        }
        return true;
    }
    if(c == '?' && !eboot_ansi_count && !eboot_ansi_args[0])
    {
        eboot_ansi_private = true;
        return true;
    }
    if(c >= '0' && c <= '9')
    {
        unsigned int *arg = &eboot_ansi_args[eboot_ansi_count];
        if(*arg <= 1000) *arg = *arg * 10 + c - '0';
        else eboot_ansi_invalid = true;
        return true;
    }
    if(c == ';')
    {
        if(eboot_ansi_count + 1 < ARRAY_SIZE(eboot_ansi_args)) eboot_ansi_count++;
        else eboot_ansi_invalid = true;
        return true;
    }
    if(c >= 0x40 && c <= 0x7e)
    {
        if(!eboot_ansi_invalid) eboot_csi(c);
        eboot_ansi_state = EBOOT_GROUND;
        return true;
    }
    eboot_ansi_invalid = true;
    return true;
}

static void eboot_screen_putc(u8 c)
{
    if(eboot_ansi_feed(c)) return;
    if(c == '\n' || c == '\v' || c == '\f') { eboot_newline(); return; }
    if(c == '\r') { eboot_screen.column = 0; eboot_pending_wrap = false; return; }
    if(c == '\b')
    {
        if(eboot_pending_wrap) eboot_pending_wrap = false;
        else if(eboot_screen.column) eboot_screen.column--;
        return;
    }
    if(c == '\t')
    {
        eboot_pending_wrap = false;
        eboot_screen.column = min((eboot_screen.column + 8) & ~7UL,
                                  eboot_screen.cols - 1);
        return;
    }
    if(c < 32 || (c >= 127 && c < 160)) return;
    if(eboot_pending_wrap) eboot_newline();
    eboot_draw_glyph(c, EBOOT_MARGIN + eboot_screen.column * EBOOT_GLYPH_W,
                     EBOOT_MARGIN + eboot_screen.line * EBOOT_GLYPH_H);
    if(eboot_screen.column + 1 < eboot_screen.cols) eboot_screen.column++;
    else eboot_pending_wrap = eboot_wrap;
}

static bool eboot_cursor_visible;
static u8 eboot_cursor_saved[EBOOT_GLYPH_W];

static void eboot_cursor_hide(void)
{
    unsigned long x, y;
    volatile u8 *dst;

    if(!eboot_cursor_visible)
        return;

    x = EBOOT_MARGIN +
        eboot_screen.column * EBOOT_GLYPH_W;

    y = EBOOT_MARGIN +
        eboot_screen.line * EBOOT_GLYPH_H +
        EBOOT_GLYPH_H - 2;

    dst = eboot_screen.fb +
          y * eboot_screen.stride + x;

    for(unsigned long i = 0; i < EBOOT_GLYPH_W; i++)
        dst[i] = eboot_cursor_saved[i];

    eboot_cursor_visible = false;
}

static void eboot_cursor_show(void)
{
    unsigned long x, y;
    volatile u8 *dst;
    const u8 *under;

    if(!eboot_cursor_enabled || eboot_cursor_visible ||
       eboot_screen.column >= eboot_screen.cols)
        return;

    x = EBOOT_MARGIN +
        eboot_screen.column * EBOOT_GLYPH_W;

    y = EBOOT_MARGIN +
        eboot_screen.line * EBOOT_GLYPH_H +
        EBOOT_GLYPH_H - 2;

    dst = eboot_screen.fb +
          y * eboot_screen.stride + x;

    under = eboot_screen.background +
            y * eboot_screen.width + x;

    for(unsigned long i = 0; i < EBOOT_GLYPH_W; i++)
    {
        eboot_cursor_saved[i] = dst[i];
        dst[i] = eboot_compose(true, under[i]);
    }

    eboot_cursor_visible = true;
}

static void eboot_write_bytes(const u8 *s, size_t n)
{
    unsigned long flags;

    if(!eboot_screen.fb)
        return;

    raw_spin_lock_irqsave(&eboot_screen_lock, flags);

    if(restore_ui_active)
    {
        raw_spin_unlock_irqrestore(&eboot_screen_lock, flags);
        return;
    }
    eboot_cursor_hide();

    while(n--)
        eboot_screen_putc(*s++);

    eboot_cursor_show();

    raw_spin_unlock_irqrestore(&eboot_screen_lock, flags);
}

/* ioremap is available by initcall time, not during setup_arch(). */
static int __init eboot_palette_init(void)
{
    bool used[256] = { false };
    unsigned int count = 0;
    unsigned long flags;
    unsigned long gpu;

    if(!eboot_screen.fb || !emex64_board.gpu_regs)
        return 0;

    used[0] = true;
    used[EBOOT_TEXT_COLOR] = true;
    for(unsigned long i = 0;
        i < eboot_screen.width * eboot_screen.height; i++)
        used[eboot_screen.background[i]] = true;

    /* Never overwrite palette indices present in the inherited logo. */
    for(int i = 254; i > 0 && count < ARRAY_SIZE(eboot_ansi_index); i--)
    {
        if(!used[i])
        {
            used[i] = true;
            eboot_ansi_index[count++] = i;
        }
    }
    if(count != ARRAY_SIZE(eboot_ansi_index))
    {
        pr_warn("eboot: not enough unused palette entries for ANSI colors\n");
        return 0;
    }

    gpu = (unsigned long)ioremap(emex64_board.gpu_regs, EBOOT_GPU_REGS_SIZE);
    if(!gpu)
    {
        pr_warn("eboot: could not map GPU palette\n");
        return 0;
    }

    raw_spin_lock_irqsave(&eboot_screen_lock, flags);
    for(unsigned int i = 0; i < ARRAY_SIZE(eboot_ansi_index); i++)
    {
        unsigned int index = eboot_ansi_index[i];

        emex64_write(gpu + EBOOT_GPU_PALETTE + index * 8, eboot_ansi_rgb[i]);
        eboot_color_pixel[index] = true;
    }
    if(restore_ui_requested)
    {
        restore_gray_index[0] = 0;
        restore_gray_count = 1;
        for(int p = 254; p > 0 && restore_gray_count < RESTORE_GRAY_LEVELS - 1; p--)
        {
            if(!used[p])
            {
                used[p] = true;
                restore_gray_index[restore_gray_count++] = p;
            }
        }
        restore_gray_index[restore_gray_count++] = EBOOT_TEXT_COLOR;
        for(unsigned int i = 1; i + 1 < restore_gray_count; i++)
        {
            unsigned int v = (i * 255 + (restore_gray_count - 1) / 2) / (restore_gray_count - 1);
            if(i == 1)
            {
                v = restore_track_luma();
            }
            else if(i == restore_gray_count - 2)
            {
                v = restore_fill_luma();
            }
            unsigned int index = restore_gray_index[i];
            emex64_write(gpu + EBOOT_GPU_PALETTE + index * 8, v * 0x010101U);
            eboot_color_pixel[index] = true;
        }
        for(unsigned int v = 0; v < 256; v++)
        {
            unsigned int best = 256, index = 0;
            unsigned int delta = v > 0x55U ? v - 0x55U : 0x55U - v;
            best = delta;
            index = eboot_ansi_index[8];
            for(unsigned int i = 0; i < restore_gray_count; i++)
            {
                unsigned int shade = (i * 255 + (restore_gray_count - 1) / 2) / (restore_gray_count - 1);
                if(i == 1)
                {
                    shade = restore_track_luma();
                }
                else if(i == restore_gray_count - 2)
                {
                    shade = restore_fill_luma();
                }
                delta = v > shade ? v - shade : shade - v;
                if(delta < best)
                {
                    best = delta;
                    index = restore_gray_index[i];
                }
            }
            restore_luma_index[v] = index;
        }
    }
    eboot_colors_ready = true;
    raw_spin_unlock_irqrestore(&eboot_screen_lock, flags);
    iounmap((void __iomem *)gpu);
    return 0;
}
subsys_initcall(eboot_palette_init);

static bool restore_capsule_contains(long x, long y, long width, long height)
{
    long r, cx, cy, dx, dy;

    if(width <= 0 || x < 0 || x >= width || y < 0 || y >= height)
    {
        return false;
    }

    r = height / 2;
    cy = height / 2;
    cx = clamp(x, r, max(r, width - r));
    dx = x - cx;
    dy = y - cy;
    return dx * dx + dy * dy <= r * r;
}

static bool restore_fill_contains(long x, long y, long fill_width, long height)
{
    long r, cx, cy, dx, dy;

    if(fill_width <= 0 || x < 0 || x >= fill_width || y < 0 || y >= height)
    {
        return false;
    }

    r = height / 2;
    cy = height / 2;
    cx = fill_width < height ? fill_width - r : clamp(x, r, fill_width - r);
    dx = x - cx;
    dy = y - cy;
    return dx * dx + dy * dy <= r * r;
}

static u8 restore_capsule_pixel(unsigned long x, unsigned long y, long track_width, long fill_width, long height)
{
    long px = x * 256, py = y * 256;
    long radius = height / 2;
    unsigned int track_luma = restore_track_luma();
    unsigned int fill_luma = restore_fill_luma();
    unsigned int track_sq = track_luma * track_luma;
    unsigned int fill_sq = fill_luma * fill_luma;
    unsigned int sum = 0;

    if(px >= radius && px + 256 <= track_width - radius)
    {
        if(fill_width >= height && px + 256 <= fill_width - radius)
        {
            return restore_luma_index[fill_luma];
        }
        if(px >= fill_width)
        {
            return restore_luma_index[track_luma];
        }
    }

    for(unsigned int sy = 0; sy < 8; sy++)
    {
        for(unsigned int sx = 0; sx < 8; sx++)
        {
            long sample_x = px + sx * 32 + 16;
            long sample_y = py + sy * 32 + 16;

            if(!restore_capsule_contains(sample_x, sample_y, track_width, height))
            {
                continue;
            }
            if(restore_fill_contains(sample_x, sample_y, fill_width, height))
            {
                sum += fill_sq;
            }
            else
            {
                sum += track_sq;
            }
        }
    }
    return restore_luma_index[int_sqrt((sum + 32) / 64)];
}

#define RESTORE_FRAME_MS    16U
#define RESTORE_BUFFER_MS   180U
#define RESTORE_EASE_MS     100U
#define RESTORE_MAX_RATE    300U

static unsigned long restore_bar_x, restore_bar_y;
static unsigned long restore_bar_w, restore_bar_h;
static long restore_displayed_fill, restore_target_fill;
static long restore_buffered_fill;
static u32 restore_last_progress;
static ktime_t restore_last_frame;

static void restore_progress_frame(struct work_struct *work);
static DECLARE_DELAYED_WORK(restore_progress_work, restore_progress_frame);

static void restore_draw_bar(long fill, long previous)
{
    long track_width = restore_bar_w * 256;
    long height = restore_bar_h * 256;
    unsigned long first = 0, end = restore_bar_w;

    if(previous >= 0)
    {
        if(previous == fill)
        {
            return;
        }
        first = max_t(long, 0, min(previous, fill) - height) / 256;
        end = min_t(unsigned long, restore_bar_w, (max(previous, fill) + 255) / 256);
    }

    for(unsigned long y = 0; y < restore_bar_h; y++)
    {
        volatile u8 *row = eboot_screen.fb + (restore_bar_y + y) * eboot_screen.stride + restore_bar_x;
        for(unsigned long x = first; x < end; x++)
        {
            row[x] = restore_capsule_pixel(x, y, track_width, fill, height);
        }
    }
}

static void restore_progress_frame(struct work_struct *work)
{
    unsigned long flags;
    ktime_t now;
    long remaining, step, max_step, previous;
    u32 elapsed;

    raw_spin_lock_irqsave(&eboot_screen_lock, flags);
    if(!restore_ui_active)
    {
        goto out;
    }

    remaining = restore_target_fill - restore_displayed_fill;
    if(remaining <= 0)
    {
        goto out;
    }

    now = ktime_get();
    elapsed = (u32)clamp_t(s64, ktime_ms_delta(now, restore_last_frame), 1, 100);
    restore_last_frame = now;
    max_step = max_t(long, 1, (long)((u64)restore_bar_w * 256 * RESTORE_MAX_RATE * elapsed / 1000000ULL));
    remaining = restore_target_fill - restore_buffered_fill;
    if(remaining > 0)
    {
        step = remaining <= 64 ? remaining : max_t(long, 1, remaining * elapsed / (RESTORE_BUFFER_MS + elapsed));
        restore_buffered_fill += step;
    }

    remaining = restore_buffered_fill - restore_displayed_fill;
    if(remaining > 0)
    {
        step = (remaining <= 64 && restore_buffered_fill == restore_target_fill) ? remaining : max_t(long, 1, remaining * elapsed / (RESTORE_EASE_MS + elapsed));
        previous = restore_displayed_fill;
        restore_displayed_fill += min(step, max_step);
        restore_draw_bar(restore_displayed_fill, previous);
    }

    if(restore_displayed_fill < restore_target_fill)
    {
        schedule_delayed_work(&restore_progress_work, msecs_to_jiffies(RESTORE_FRAME_MS));
    }

out:
    raw_spin_unlock_irqrestore(&eboot_screen_lock, flags);
}

static ssize_t restore_progress_write(struct file *file, const char __user *buf, size_t len, loff_t *pos)
{
    u32 progress;
    unsigned long flags, w, h, x0, y0, bw, bh;
    unsigned long left, right, top, bottom;
    long target;

    if(len != sizeof(progress))
    {
        return -EINVAL;
    }
    if(copy_from_user(&progress, buf, sizeof(progress)))
    {
        return -EFAULT;
    }
    if(progress > 1000)
    {
        return -EINVAL;
    }
    if(!eboot_screen.fb || !eboot_colors_ready)
    {
        return -ENODEV;
    }

    raw_spin_lock_irqsave(&eboot_screen_lock, flags);
    if(!restore_ui_active)
    {
        w = eboot_screen.width;
        h = eboot_screen.height;

        left = w;
        right = 0;
        top = h;
        bottom = 0;

        for(unsigned long y = 0; y < h; y++)
        {
            for(unsigned long x = 0; x < w; x++)
            {
                if(eboot_screen.background[y * w + x])
                {
                    left = min(left, x);
                    right = max(right, x);
                    top = min(top, y);
                    bottom = max(bottom, y);
                }
            }
        }

        if(left > right || top > bottom)
        {
            raw_spin_unlock_irqrestore(&eboot_screen_lock, flags);
            return -ENODEV;
        }

        bw = RESTORE_BAR_WIDTH * restore_ui_scale;
        bh = RESTORE_BAR_HEIGHT * restore_ui_scale;
        if(bw > w)
        {
            raw_spin_unlock_irqrestore(&eboot_screen_lock, flags);
            return -ENOSPC;
        }

        x0 = (w - bw) / 2;
        unsigned long center = (94 * h) / 100;
        unsigned long offset = 34 * restore_ui_scale + bh / 2;

        if(center < offset)
        {
            raw_spin_unlock_irqrestore(&eboot_screen_lock, flags);
            return -ENOSPC;
        }
        y0 = center - offset;
        if(bw < 16 || y0 >= h || bh > h - y0)
        {
            raw_spin_unlock_irqrestore(&eboot_screen_lock, flags);
            return -ENOSPC;
        }
        eboot_cursor_hide();
        for(unsigned long y = 0; y < h; y++)
        {
            memcpy((u8 *)eboot_screen.fb + y * eboot_screen.stride, eboot_screen.background + y * w, w);
        }
        restore_bar_x = x0;
        restore_bar_y = y0;
        restore_bar_w = bw;
        restore_bar_h = bh;
        restore_displayed_fill = 0;
        restore_target_fill = 0;
        restore_buffered_fill = 0;
        restore_last_progress = 0;
        restore_ui_active = true;
        restore_draw_bar(0, -1);
    }

    target = (restore_bar_w * 256 * progress) / 1000;

    if(progress < restore_last_progress)
    {
        restore_displayed_fill = target;
        restore_target_fill = target;
        restore_buffered_fill = target;
        restore_draw_bar(target, -1);
    }
    else
    {
        if(restore_displayed_fill == restore_target_fill)
        {
            restore_last_frame = ktime_get();
        }

        restore_target_fill = target;
        if(restore_displayed_fill < restore_target_fill)
        {
            schedule_delayed_work(&restore_progress_work, msecs_to_jiffies(RESTORE_FRAME_MS));
        }
    }
    restore_last_progress = progress;

    raw_spin_unlock_irqrestore(&eboot_screen_lock, flags);
    return sizeof(progress);
}

static const struct file_operations restore_progress_fops = {
    .owner = THIS_MODULE,
    .write = restore_progress_write,
};

static struct miscdevice restore_progress_dev = {
    .minor = MISC_DYNAMIC_MINOR,
    .name = "restore-progress",
    .fops = &restore_progress_fops,
    .mode = 0200,
};

static int __init restore_progress_init(void)
{
    if(!restore_ui_requested || !eboot_screen.fb || !eboot_colors_ready)
    {
        return 0;
    }
    return misc_register(&restore_progress_dev);
}

device_initcall(restore_progress_init);

#ifdef CONFIG_TTY
static struct tty_driver *eboot_tty_driver;
static struct tty_port eboot_tty_port;

#ifdef CONFIG_INPUT

static bool eboot_caps;

static const u8 eboot_keymap[KEY_MAX + 1] = {
    [KEY_1] = '1', [KEY_2] = '2',
    [KEY_3] = '3', [KEY_4] = '4',
    [KEY_5] = '5', [KEY_6] = '6',
    [KEY_7] = '7', [KEY_8] = '8',
    [KEY_9] = '9', [KEY_0] = '0',

    [KEY_Q] = 'q', [KEY_W] = 'w',
    [KEY_E] = 'e', [KEY_R] = 'r',
    [KEY_T] = 't', [KEY_Y] = 'y',
    [KEY_U] = 'u', [KEY_I] = 'i',
    [KEY_O] = 'o', [KEY_P] = 'p',

    [KEY_A] = 'a', [KEY_S] = 's',
    [KEY_D] = 'd', [KEY_F] = 'f',
    [KEY_G] = 'g', [KEY_H] = 'h',
    [KEY_J] = 'j', [KEY_K] = 'k',
    [KEY_L] = 'l',

    [KEY_Z] = 'z', [KEY_X] = 'x',
    [KEY_C] = 'c', [KEY_V] = 'v',
    [KEY_B] = 'b', [KEY_N] = 'n',
    [KEY_M] = 'm',

    [KEY_SPACE] = ' ',
    [KEY_ENTER] = '\r',
    [KEY_KPENTER] = '\r',
    [KEY_BACKSPACE] = 127,
    [KEY_TAB] = '\t',
    [KEY_ESC] = 27,
    [KEY_MINUS] = '-',
    [KEY_EQUAL] = '=',
    [KEY_LEFTBRACE] = '[',
    [KEY_RIGHTBRACE] = ']',
    [KEY_SEMICOLON] = ';',
    [KEY_APOSTROPHE] = '\'',
    [KEY_GRAVE] = '`',
    [KEY_BACKSLASH] = '\\',
    [KEY_COMMA] = ',',
    [KEY_DOT] = '.',
    [KEY_SLASH] = '/',
};

static const u8 eboot_shiftmap[KEY_MAX + 1] = {
    [KEY_1] = '!', [KEY_2] = '@',
    [KEY_3] = '#', [KEY_4] = '$',
    [KEY_5] = '%', [KEY_6] = '^',
    [KEY_7] = '&', [KEY_8] = '*',
    [KEY_9] = '(', [KEY_0] = ')',
    [KEY_MINUS] = '_',
    [KEY_EQUAL] = '+',
    [KEY_LEFTBRACE] = '{',
    [KEY_RIGHTBRACE] = '}',
    [KEY_SEMICOLON] = ':',
    [KEY_APOSTROPHE] = '"',
    [KEY_GRAVE] = '~',
    [KEY_BACKSLASH] = '|',
    [KEY_COMMA] = '<',
    [KEY_DOT] = '>',
    [KEY_SLASH] = '?',
};

static void eboot_input_event(struct input_handle *handle,
                              unsigned int type,
                              unsigned int code,
                              int value)
{
    struct input_dev *dev = handle->dev;
    bool shift, ctrl;
    u8 c;

    if(type != EV_KEY || !value || code > KEY_MAX)
        return;

    if(code == KEY_CAPSLOCK)
    {
        if(value == 1)
            eboot_caps = !eboot_caps;
        return;
    }

    shift = test_bit(KEY_LEFTSHIFT, dev->key) ||
            test_bit(KEY_RIGHTSHIFT, dev->key);

    ctrl = test_bit(KEY_LEFTCTRL, dev->key) ||
           test_bit(KEY_RIGHTCTRL, dev->key);

    /* Readline uses CSI arrows (or SS3 in application cursor mode). */
    {
        const char *seq = NULL;
        bool app = READ_ONCE(eboot_app_cursor);

        switch(code)
        {
            case KEY_UP: seq = app ? "\033OA" : "\033[A"; break;
            case KEY_DOWN: seq = app ? "\033OB" : "\033[B"; break;
            case KEY_RIGHT: seq = app ? "\033OC" : "\033[C"; break;
            case KEY_LEFT: seq = app ? "\033OD" : "\033[D"; break;
            case KEY_HOME: seq = "\033[H"; break;
            case KEY_END: seq = "\033[F"; break;
            case KEY_DELETE: seq = "\033[3~"; break;
            case KEY_INSERT: seq = "\033[2~"; break;
            case KEY_PAGEUP: seq = "\033[5~"; break;
            case KEY_PAGEDOWN: seq = "\033[6~"; break;
        }
        if(seq)
        {
            tty_insert_flip_string(&eboot_tty_port, (const u8 *)seq, strlen(seq));
            tty_flip_buffer_push(&eboot_tty_port);
            return;
        }
    }
    c = eboot_keymap[code];

    if(!c)
        return;

    if(c >= 'a' && c <= 'z')
    {
        if(ctrl)
            c &= 0x1f;
        else if(shift ^ eboot_caps)
            c -= 'a' - 'A';
    }
    else if(shift && eboot_shiftmap[code])
    {
        c = eboot_shiftmap[code];
    }

    if(tty_insert_flip_char(&eboot_tty_port, c, TTY_NORMAL))
        tty_flip_buffer_push(&eboot_tty_port);
}

static int eboot_input_connect(
    struct input_handler *handler,
    struct input_dev *dev,
    const struct input_device_id *id)
{
    struct input_handle *handle;
    int err;

    handle = kzalloc(sizeof(*handle), GFP_KERNEL);

    if(!handle)
        return -ENOMEM;

    handle->dev = dev;
    handle->handler = handler;
    handle->name = "eboot-keyboard";

    err = input_register_handle(handle);
    if(err)
        goto fail;

    err = input_open_device(handle);
    if(err)
        goto unregister;

    return 0;

unregister:
    input_unregister_handle(handle);
fail:
    kfree(handle);
    return err;
}

static void eboot_input_disconnect(struct input_handle *handle)
{
    input_close_device(handle);
    input_unregister_handle(handle);
    kfree(handle);
}

static const struct input_device_id eboot_input_ids[] = {
    {
        .flags = INPUT_DEVICE_ID_MATCH_EVBIT |
                 INPUT_DEVICE_ID_MATCH_KEYBIT,

        .evbit = {
            BIT_MASK(EV_KEY)
        },

        .keybit = {
            [BIT_WORD(KEY_A)] = BIT_MASK(KEY_A),
        },
    },
    { }
};

static struct input_handler eboot_input_handler = {
    .name       = "eboot-keyboard",
    .event      = eboot_input_event,
    .connect    = eboot_input_connect,
    .disconnect = eboot_input_disconnect,
    .id_table   = eboot_input_ids,
};

#endif

static int eboot_tty_install(struct tty_driver *driver, struct tty_struct *tty)
{
    int ret = tty_port_install(&eboot_tty_port, driver, tty);

    if(!ret)
    {
        tty->winsize.ws_row = eboot_screen.rows;
        tty->winsize.ws_col = eboot_screen.cols;
        tty->winsize.ws_xpixel = eboot_screen.width;
        tty->winsize.ws_ypixel = eboot_screen.height;
    }
    return ret;
}

static int eboot_tty_open(struct tty_struct *tty, struct file *filp)
{
    return tty_port_open(&eboot_tty_port, tty, filp);
}

static void eboot_tty_close(struct tty_struct *tty, struct file *filp)
{
    tty_port_close(&eboot_tty_port, tty, filp);
}

static ssize_t eboot_tty_write(struct tty_struct *tty, const u8 *buf, size_t count)
{
    eboot_write_bytes(buf, count);
    return count;
}

static unsigned int eboot_tty_write_room(struct tty_struct *tty)
{
    return 256;
}

static const struct tty_operations eboot_tty_ops = {
    .install = eboot_tty_install,
    .open = eboot_tty_open,
    .close = eboot_tty_close,
    .write = eboot_tty_write,
    .write_room = eboot_tty_write_room,
};

static const struct tty_port_operations eboot_port_ops = { };

static struct tty_driver *eboot_console_device(struct console *con, int *index)
{
    *index = 0;
    return eboot_tty_driver;
}

static int __init eboot_tty_init(void)
{
    struct tty_driver *driver;
    int err;

    if(!eboot_screen.fb)
        return 0;
    driver = tty_alloc_driver(1, TTY_DRIVER_REAL_RAW);
    if(IS_ERR(driver))
        return PTR_ERR(driver);
    tty_port_init(&eboot_tty_port);
    eboot_tty_port.ops = &eboot_port_ops;
    driver->driver_name = "eboot";
    driver->name = "ttyEboot";
    driver->major = 0;
    driver->minor_start = 0;
    driver->type = TTY_DRIVER_TYPE_SYSTEM;
    driver->subtype = SYSTEM_TYPE_TTY;
    driver->init_termios = tty_std_termios;
    driver->init_termios.c_cflag |= CLOCAL;
    tty_set_operations(driver, &eboot_tty_ops);
    tty_port_link_device(&eboot_tty_port, driver, 0);
    err = tty_register_driver(driver);
    if(err)
    {
        tty_port_destroy(&eboot_tty_port);
        tty_driver_kref_put(driver);
        return err;
    }
    eboot_tty_driver = driver;

#ifdef CONFIG_INPUT
    err = input_register_handler(&eboot_input_handler);

    if(err)
        pr_err("eboot: keyboard handler failed: %d\n", err);
    else
        pr_info("eboot: keyboard input enabled\n");
#endif

    return 0;
}
device_initcall(eboot_tty_init);
#endif

static void eboot_console_write(struct console *con, const char *s, unsigned int n)
{
    eboot_write_bytes((const u8 *)s, n);
}

static struct console eboot_console = {
    .name = "eboot",
    .write = eboot_console_write,
#ifdef CONFIG_TTY
    .device = eboot_console_device,
#endif
    .flags = CON_PRINTBUFFER,
    .index = 0,
};

static bool __init eboot_console_prepare(void)
{
    struct emex64_board *b = &emex64_board;
    unsigned long stride = emex64_boot_info.fb_stride;
    unsigned long w = b->fb_width, h = b->fb_height;
    unsigned long bytes;

    if(emex64_boot_info.fb_format != 1 ||
       w < EBOOT_MARGIN + EBOOT_GLYPH_W || h < EBOOT_MARGIN + EBOOT_GLYPH_H ||
       w > 8192 || h > 8192 || stride < w || stride > 32768 ||
       !b->fb_base || b->fb_base >= b->memory_size ||
       h > (b->memory_size - b->fb_base) / stride ||
       !memblock_is_region_memory(b->fb_base, stride * h))
        return false;

    bytes = w * h;
    if(bytes > 16UL * 1024 * 1024)
        return false;
    eboot_background_pa = memblock_phys_alloc(bytes, PAGE_SIZE);
    if(!eboot_background_pa)
        return false;
    eboot_screen.width = w;
    eboot_screen.height = h;
    eboot_screen.stride = stride;
    eboot_screen.rows = (h - EBOOT_MARGIN) / EBOOT_GLYPH_H;
    eboot_screen.cols = (w - EBOOT_MARGIN) / EBOOT_GLYPH_W;
    return true;
}

static void __init eboot_console_start(void)
{
    unsigned long x, y, next_line = 0;
    unsigned long screen_y = emex64_boot_info.screen_y;
    struct emex64_board *b = &emex64_board;

    eboot_screen.fb = __va(b->fb_base);
    eboot_screen.background = __va(eboot_background_pa);
    if(screen_y > EBOOT_MARGIN)
        next_line = (screen_y - EBOOT_MARGIN) / EBOOT_GLYPH_H;

    for(y = 0; y < eboot_screen.height; y++)
    {
        for(x = 0; x < eboot_screen.width; x++)
        {
            u8 p = eboot_screen.fb[y * eboot_screen.stride + x];
            eboot_screen.background[y * eboot_screen.width + x] =
                p == EBOOT_TEXT_COLOR ? 0 : p;
            if(p == EBOOT_TEXT_COLOR && y >= EBOOT_MARGIN)
                next_line = max(next_line, (y - EBOOT_MARGIN) / EBOOT_GLYPH_H + 1);
        }
    }
    eboot_screen.line = min(next_line, eboot_screen.rows - 1);
    if(next_line >= eboot_screen.rows)
        eboot_scroll();
    eboot_screen.column = 0;
    add_preferred_console("eboot", 0, NULL);
    register_console(&eboot_console);
    pr_info("emex64: eBoot indexed console active (no framebuffer mode change)\n");
}

#ifdef CONFIG_EMEX64_SSV

static bool __init emex64_ssv_protected_arg(const char *param)
{
    static const char * const protected[] = {
        "root",
        "rootfstype",
        "rootflags",
        "rootwait",
        "rootdelay",
        "init",
        "rdinit",
        "rw",
        "ro",
        "dm-mod.create",
        "dm-mod.waitfor",
        "bootconfig",
    };

    for(size_t i = 0; i < ARRAY_SIZE(protected); i++)
    {
        if(parameq(param, protected[i]))
        {
            return true;
        }
    }

    return false;
}


static void __init emex64_ssv_append_args(char *dst,
                                          const char *src,
                                          size_t size)
{
    static char scratch[E64BOOT_INFO_CMDLINE_SIZE] __initdata;
    char *p, *next, *param, *val;

    if(strscpy(scratch, src, sizeof(scratch)) < 0)
    {
        return;
    }

    p = skip_spaces(scratch);

    while(*p)
    {
        const char *raw = src + (p - scratch);
        size_t used = strlen(dst);
        size_t len;
        bool quoted = false;

        next = next_arg(p, &param, &val);
        len = next - p;

        while(len && isspace(raw[len - 1]))
        {
            len--;
        }

        for(size_t i = 0; i < len; i++)
        {
            if(raw[i] == '"')
            {
                quoted = !quoted;
            }
        }

        if(quoted)
        {
            pr_warn("SSV: malformed boot argument\n");
            break;
        }

        /* do not permit arguments to be passed directly to init */
        if(!val && !strcmp(param, "--"))
        {
            break;
        }

        if(emex64_ssv_protected_arg(param))
        {
            pr_warn("SSV: ignoring boot argument '%s'\n", param);
            p = next;
            continue;
        }

        /* never append a partially truncated argument */
        if(used + len + 2 > size)
        {
            pr_warn("SSV: boot command line exhausted\n");
            break;
        }

        if(used)
        {
            dst[used++] = ' ';
        }

        memcpy(dst + used, raw, len);
        dst[used + len] = '\0';

        p = next;
    }
}

#endif /* CONFIG_EMEX64_SSV */

void __init setup_arch(char **cmdline_p)
{
    struct emex64_board *b = &emex64_board;
    phys_addr_t kernel_end = PAGE_ALIGN(__pa_symbol(_end));
    bool recovery = false;
    bool eboot_console_ready = false;

#ifdef CONFIG_BLK_DEV_INITRD
    /* Native eBEC external ramdisk, not an ordinary EFI boot. */
    recovery = emex64_boot_info.magic == E64BOOT_INFO_MAGIC &&
               emex64_boot_info.version >= 6 &&
               !b->efi_system_table && phys_initrd_start && phys_initrd_size;
#endif
    init_mm.start_code = (unsigned long)_stext;
    init_mm.end_code = (unsigned long)_etext;
    init_mm.end_data = (unsigned long)_edata;
    init_mm.brk = (unsigned long)_end;
    strscpy(boot_command_line, CONFIG_CMDLINE, COMMAND_LINE_SIZE);

    if(b->cmdline)
    {
#ifdef CONFIG_EMEX64_SSV
        emex64_ssv_append_args(boot_command_line, b->cmdline, COMMAND_LINE_SIZE);
#else
        strlcat(boot_command_line, " ", COMMAND_LINE_SIZE);
        strlcat(boot_command_line, b->cmdline, COMMAND_LINE_SIZE);
#endif /* CONFIG_EMEX64_SSV */
    }

    *cmdline_p = boot_command_line;
    emex64_display = !recovery && b->fb_base && b->gpu_regs &&
                     b->fb_width && b->fb_height;
    pr_info("emex64: %lu MiB of RAM, %lu cores, console on the %s\n", b->memory_size >> 20, b->cores, emex64_display ? "screen" : "UART");
    parse_early_param();
    memblock_add(0, b->memory_size);
    if(b->firmware_end > b->memory_size || kernel_end > b->memory_size || __pa_symbol(_text) >= kernel_end)
    {
        panic("emex64: invalid boot memory layout");
    }
    if(memblock_reserve(0, max_t(phys_addr_t, PAGE_SIZE, b->firmware_end)) || memblock_reserve(__pa_symbol(_text), kernel_end - __pa_symbol(_text)))
    {
        panic("emex64: cannot reserve boot memory");
    }
    else if(b->fb_base && b->fb_base < b->memory_size)
    {
        memblock_reserve(b->fb_base, b->memory_size - b->fb_base);
    }
    emex64_initrd_reserve();
    min_low_pfn = 0;
    max_low_pfn = max_pfn = PFN_DOWN(memblock_end_of_DRAM());
    high_memory = __va(max_low_pfn << PAGE_SHIFT);
    memblock_set_current_limit(EARLY_MAP);
    if(recovery)
        eboot_console_ready = eboot_console_prepare();
    paging_init();
    /* Preserve eBEC's indexed mode and logo in recovery. */
    if(!recovery)
        emex64_fb_setup();
    else if(eboot_console_ready)
        eboot_console_start();
    else
        pr_warn("emex64: invalid eBoot display or no snapshot memory; console on UART\n");
    if(!eboot_console_ready && !strstr(boot_command_line, "console="))
    {
        add_preferred_console(emex64_display ? "tty" : "ttyS", 0, NULL);
    }
    smp_init_cpus();
}

static unsigned long emex64_cpu_model, emex64_isa;
static char emex64_cpu_vendor[9];
static char emex64_cpu_brand[CPUID_BRAND_SIZE + 1] = "emex64";
static void __init cpuid_string(char *s, unsigned long reg, unsigned int size)
{
    unsigned int i;
    for(i = 0; i < size; i += 8)
    {
        u64 q = emex64_read(EMEX64_CPUID + reg + i);
        unsigned int b;
        for(b = 0; b < 8; b++)
        {
            s[i + b] = (char)(q >> (8 * b));
        }
    }
    s[size] = 0;
}

static bool emex64_nopac __initdata;
static int __init emex64_nopac_setup(char *str)
{
    emex64_nopac = true;
    return 0;
}
early_param("nopac", emex64_nopac_setup);
static int __init emex64_cpu_identify(void)
{
    unsigned long isa = csr_read(CR_ISA);
    emex64_isa = isa & 0xffff;
    emex64_cpu_model = (isa >> 32) & 0xffff;
    if(isa & ISA_EXT_PAC)
    {
        strscpy(init_utsname()->machine, "emex64e", sizeof(init_utsname()->machine));
    }
    if((isa & ISA_EXT_PAC) && emex64_nopac)
    {
        pr_info("emex64e: pointer authentication off for user code (nopac)%s\n", emex64_pac_kernel() ? ", on for the kernel" : "");
    }
    else if(isa & ISA_EXT_PAC)
    {
        emex64_has_pac = true;
        emex64_pac_enable_cpu();
        pr_info("emex64e: pointer authentication for user code%s\n", emex64_pac_kernel() ? " and the kernel" : "");
    }
    if(!emex64_cpu_model)
    {
        return 0;
    }
    cpuid_string(emex64_cpu_vendor, CPUID_VENDOR, 8);
    cpuid_string(emex64_cpu_brand, CPUID_BRAND, CPUID_BRAND_SIZE);
    pr_info("emex64: CPU %s by %s, LA64-v%lu\n", emex64_cpu_brand, emex64_cpu_vendor, emex64_isa);
    return 0;
}
early_initcall(emex64_cpu_identify);
static int show_cpuinfo(struct seq_file *m, void *v)
{
    unsigned long cpu = (unsigned long)v - 1;
    seq_printf(m, "processor\t: %lu\n", cpu);
    if(emex64_cpu_vendor[0])
    {
        seq_printf(m, "vendor_id\t: %s\n", emex64_cpu_vendor);
    }
    seq_printf(m, "model name\t: %s\n", emex64_cpu_brand);
    if(emex64_cpu_model)
    {
        seq_printf(m, "model\t\t: %lu\n", emex64_cpu_model);
    }
    seq_printf(m, "isa\t\t: LA64-v%lu\n", emex64_isa);
    seq_printf(m, "features\t:%s\n", emex64_has_pac ? " pac" : "");
    seq_printf(m, "BogoMIPS\t: %lu.%02lu\n\n", loops_per_jiffy / (500000 / HZ), (loops_per_jiffy / (5000 / HZ)) % 100);
    return 0;
}

static void *c_start(struct seq_file *m, loff_t *pos)
{
    if(*pos == nr_cpu_ids)
    {
        return NULL;
    }
    *pos = cpumask_next(*pos - 1, cpu_online_mask);
    if(*pos >= nr_cpu_ids)
    {
        return NULL;
    }
    return (void *)(unsigned long)(*pos + 1);
}

static void *c_next(struct seq_file *m, void *v, loff_t *pos)
{
    (*pos)++;
    return c_start(m, pos);
}

static void c_stop(struct seq_file *m, void *v)
{
}

const struct seq_operations cpuinfo_op = {
    .start    = c_start,
    .next    = c_next,
    .stop    = c_stop,
    .show    = show_cpuinfo,
};
