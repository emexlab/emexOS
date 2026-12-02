/* SPDX-License-Identifier: GPL-2.0 */

#ifndef _ASM_EMEX64_EFI_H
#define _ASM_EMEX64_EFI_H

#ifdef CONFIG_EFI
void emex64_efi_init(void);
#else
static inline void emex64_efi_init(void) {}
#endif /* CONFIG_EFI */

#endif /* _ASM_EMEX64_EFI_H */
