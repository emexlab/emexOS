/* SPDX-License-Identifier: GPL-2.0 */

#ifndef _ASM_EMEX64_ELF_H
#define _ASM_EMEX64_ELF_H

#include <uapi/linux/elf.h>
#include <linux/compat.h>
#include <asm/ptrace.h>

#define ELF_ARCH				EM_EMEX64
#define ELF_CLASS				ELFCLASS64
#define ELF_DATA				ELFDATA2LSB

#define elf_check_arch(x)		((x)->e_machine == EM_EMEX64)

#define R_EMEX64_NONE			0
#define R_EMEX64_ABS64			1
#define R_EMEX64_ABS32			2
#define R_EMEX64_ABS16			3
#define R_EMEX64_ABS8			4
#define R_EMEX64_PC64			5
#define R_EMEX64_PC32			6
#define R_EMEX64_RELATIVE		10
#define R_EMEX64_BRANCH32		17
#define R_EMEX64_BRANCH32_B4	18
#define R_EMEX64_PLT32			19
#define R_EMEX64_PLT32_B4		20

#define ELF_EXEC_PAGESIZE		PAGE_SIZE
#define ELF_ET_DYN_BASE			((TASK_SIZE / 3) * 2)
extern bool emex64_has_pac;
#define HWCAP_EMEX64_PAC		(1UL << 0)
#define ELF_HWCAP				(emex64_has_pac ? HWCAP_EMEX64_PAC : 0)
#define ELF_PLATFORM			(NULL)

#define ARCH_HAS_SETUP_ADDITIONAL_PAGES 1
struct linux_binprm;
extern int arch_setup_additional_pages(struct linux_binprm *bprm, int uses_interp);
#define ARCH_DLINFO															\
do {																		\
	NEW_AUX_ENT(AT_SYSINFO_EHDR, (elf_addr_t)current->mm->context.vdso);	\
} while (0)

typedef unsigned long elf_greg_t;
#define ELF_NGREG	(sizeof(struct user_regs_struct) / sizeof(elf_greg_t))
typedef elf_greg_t elf_gregset_t[ELF_NGREG];
typedef struct user_fp_state elf_fpregset_t;

#define CORE_DUMP_USE_REGSET
#define ELF_CORE_COPY_REGS(dest, regs)															\
do {																							\
	BUILD_BUG_ON(offsetof(struct pt_regs, epc) != offsetof(struct user_regs_struct, pc));		\
	memcpy(&(dest), (regs), sizeof(dest));														\
} while (0);

#define ELF_PLAT_INIT(regs, load_addr)															\
do {																							\
	unsigned long __sp = (regs)->sp, __pc = (regs)->epc;										\
	unsigned long __st = (regs)->status;														\
	memset((regs), 0, offsetof(struct pt_regs, epc));											\
	(regs)->sp = __sp;																			\
	(regs)->epc = __pc;																			\
	(regs)->status = __st;																		\
} while (0)

#endif /* _ASM_EMEX64_ELF_H */
