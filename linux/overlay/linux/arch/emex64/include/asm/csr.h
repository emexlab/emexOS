/* SPDX-License-Identifier: GPL-2.0 */

#ifndef _ASM_EMEX64_CSR_H
#define _ASM_EMEX64_CSR_H

#include <linux/const.h>
#include <linux/stringify.h>

/* control registers */
#define CR_EL			0
#define CR_KPAC			1	/* CR_KSP from the legacy trap model actually */
#define CR_PTB			4
#define CR_ISA			6
#define CR_STAT			7
#define CR_TVEC			8
#define CR_EPC			9
#define CR_CAUSE		10
#define CR_TVAL			11
#define CR_SCRATCH		12
#define CR_IAKEY		13
#define CR_DAKEY		14
#define CR_PAC			15

#define ISA_EXT_PAC		(_AC(1, UL) << 48)
#define PAC_USER		_AC(0x1, UL)
#define PAC_KERNEL		_AC(0x2, UL)
#define PAC_MASK		(_AC(0x3ff, UL) << 54)

#define STAT_IE			_AC(0x1, UL)
#define STAT_PIE		_AC(0x2, UL)
#define STAT_PEL_SHIFT	8
#define STAT_PEL		_AC(0x300, UL)
#define STAT_TRAPS		_AC(0x10000, UL)
#define STAT_STEP		_AC(0x20000, UL)

#define CAUSE_INTERRUPT	(_AC(1, UL) << 63)
#define CAUSE_CODE(c)	((c) & 0xff)
#define CAUSE_ACCESS(c)	(((c) >> 8) & 0xf)

/* exception codes */
#define EXC_BAD_ACCESS	1
#define EXC_PERMISSION	2
#define EXC_BAD_INSN	3
#define EXC_ARITHMETIC	4
#define EXC_PAGE_FAULT	5
#define EXC_KTRR		6
#define EXC_SVC			7
#define EXC_PAC			8
#define EXC_BRK			9
#define EXC_STEP		10

/* access types of memory faults */
#define ACCESS_READ		1
#define ACCESS_WRITE	2
#define ACCESS_EXECUTE	3

/* interrupt causes that are not interrupt controller lines */
#define IRQ_IPI			64
#define IRQ_LTIMER		65

#define PTB_ON			_AC(1, UL)
#define PTB_ASID_SHIFT	48

#ifndef __ASSEMBLER__

#define csr_read(cr)																\
({																					\
	unsigned long __v;																\
	__asm__ __volatile__("cmovb %0, " __stringify(cr) : "=r"(__v) : : "memory");	\
	__v;																			\
})

#define csr_write(cr, val)															\
do {																				\
	unsigned long __v = (unsigned long)(val);										\
	__asm__ __volatile__("cmov " __stringify(cr) ", %0"	: : "r"(__v) : "memory");	\
} while (0)

#endif /* __ASSEMBLER__ */
#endif /* _ASM_EMEX64_CSR_H */
