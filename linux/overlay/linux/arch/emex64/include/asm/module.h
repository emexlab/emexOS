/* SPDX-License-Identifier: GPL-2.0 */

#ifndef _ASM_EMEX64_MODULE_H
#define _ASM_EMEX64_MODULE_H

#include <asm-generic/module.h>

struct mod_arch_specific {
	Elf64_Shdr *plt;
	unsigned int plt_count;
	unsigned int plt_max;
};

#endif /* _ASM_EMEX64_MODULE_H */
