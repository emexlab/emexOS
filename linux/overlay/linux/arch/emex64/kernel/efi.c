/* SPDX-License-Identifier: GPL-2.0 */

#include <linux/efi.h>
#include <linux/init.h>
#include <linux/printk.h>
#include <asm/efi.h>
#include <asm/setup.h>

void __init emex64_efi_init(void)
{
	if(!emex64_board.efi_system_table)
	{
		return;
	}

	set_bit(EFI_BOOT, &efi.flags);
	set_bit(EFI_64BIT, &efi.flags);
	efi.runtime_supported_mask = 0;
}
