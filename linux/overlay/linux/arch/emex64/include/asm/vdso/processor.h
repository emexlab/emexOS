/* SPDX-License-Identifier: GPL-2.0 */

#ifndef _ASM_EMEX64_VDSO_PROCESSOR_H
#define _ASM_EMEX64_VDSO_PROCESSOR_H

#ifndef __ASSEMBLER__

#include <linux/compiler.h>

static inline void cpu_relax(void)
{
	__asm__ __volatile__("pause" ::: "memory");
}

#endif /* __ASSEMBLER__ */

#endif /* _ASM_EMEX64_VDSO_PROCESSOR_H */
