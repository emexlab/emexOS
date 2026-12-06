/* SPDX-License-Identifier: GPL-2.0 */

#ifndef _ASM_EMEX64_BOOTINFO_H
#define _ASM_EMEX64_BOOTINFO_H

#include <linux/types.h>

#define E64BOOT_INFO_MAGIC			0x4F464E4934364545UL
#define E64BOOT_INFO_VERSION		6
#define E64BOOT_INFO_CMDLINE_SIZE 	296

struct e64_boot_info {
	 /* version 1 */
	u64 magic;
	u64 version;
	u64 memory_size;		/* installed RAM in bytes */
	u64 firmware_end;		/* first byte after the firmware image + bss */
	u64 image_start;		/* load_address */
	u64 image_end;			/* load_address + memory_size of the header */
	u64 boot_device;
	u64 boot_port;
	u64 partition_lba;
	u64 partition_sectors;
	char name[32];			/* copied from the boot header */

	/* version 2 */
	u64 screen_y;
	u64 fb_base;
	u64 fb_width;
	u64 fb_height;
	u64 fb_stride;
	u64 fb_format;
	u64 gpu_regs;
	u64 cores;

	/* version 5: EFI is dead */
	u64 efi_system_table;
	u64 efi_mmap;
	u64 efi_mmap_size;
	u64 efi_mmap_desc_size;
	u64 efi_mmap_desc_version;
	char cmdline[E64BOOT_INFO_CMDLINE_SIZE];	/* added to the kernel's own */

	/* version 6: ramdisk support */
	u64 ramdisk_base;
	u64 ramdisk_size;
};

struct emex64_efi_desc {
	u32 type;
	u32 pad;
	u64 phys;
	u64 virt;
	u64 pages;
	u64 attribute;
};

extern struct e64_boot_info emex64_boot_info;

#endif /* _ASM_EMEX64_BOOTINFO_H */
