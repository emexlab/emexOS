/* SPDX-License-Identifier: GPL-2.0 */

#ifndef _ASM_EMEX64_ASM_EXTABLE_H
#define _ASM_EMEX64_ASM_EXTABLE_H

#ifdef __ASSEMBLER__

#define _ASM_EXTABLE(insn, fixup)			\
	.pushsection __ex_table, "a" %%			\
	.balign 8 %%							\
	.quad insn, fixup %%					\
	.popsection

#else

#define _ASM_EXTABLE(insn, fixup)			\
	"	.pushsection __ex_table, \"a\"\n"	\
	"	.balign 8\n"						\
	"	.quad " #insn ", " #fixup "\n"		\
	"	.popsection\n"

#endif /* __ASSEMBLER__ */

#endif /* _ASM_EMEX64_ASM_EXTABLE_H */
