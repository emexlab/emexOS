/* SPDX-License-Identifier: GPL-2.0 */

#include <linux/init.h>
#include <linux/linkage.h>
#include <asm/asm-offsets.h>
#include <asm/csr.h>
#include <asm/emex64.h>
#include <asm/page.h>
#include <asm/pgtable-bits.h>
#include <asm/thread_info.h>
#include "efi-header.S"
#define EARLY_PTES	(EARLY_MAP >> PAGE_SHIFT)
#define EARLY_PMDS	(EARLY_PTES / 1024)
#define PTE_KERNEL	(_PAGE_PRESENT | _PAGE_ACCESSED | _PAGE_DIRTY | _PAGE_READ | _PAGE_WRITE | _PAGE_EXEC)
#define PTE_MMIO	(_PAGE_PRESENT | _PAGE_ACCESSED | _PAGE_DIRTY | _PAGE_READ | _PAGE_WRITE | _PAGE_MMIO)

.macro eboot_uart address, character
	mov r4, \address
	mov r5, \character
	stq r4, r5
.endm

.macro call_setup_traps
	mov r1, 0
	cmov CR_SCRATCH, r1
	mov r1, handle_exception
	cmov CR_TVEC, r1
	mov r1, STAT_TRAPS
	cmov CR_STAT, r1
.endm
	__HEAD
	__EFI_PE_HEADER
ENTRY(_start)
	eboot_uart 0x0020000000008000, 65
	add r1, pc, emex64_boot_info@pcrel
	mov r2, 512

	ldq r3, [r0 + 8]
	cmp r3, 6
	blt .Lbootinfo_copy@pcrel

	mov r2, 528

.Lbootinfo_copy:
    cpym r1, r0, r2
	eboot_uart 0x0020000000008000, 66
	add r1, pc, early_pte@pcrel
	mov r2, 0
1:	shl r3, r2, _PAGE_PFN_SHIFT
	or r3, r3, PTE_KERNEL
	stq r1, r3
	add r1, r1, 8
	add r2, r2, 1
	cmp r2, EARLY_PTES
	blt 1b@pcrel
	add r1, pc, early_pmd@pcrel
	add r2, pc, early_pte@pcrel
	mov r4, 0
2:	shr r3, r2, PAGE_SHIFT
	shl r3, r3, _PAGE_PFN_SHIFT
	or r3, r3, _PAGE_TABLE
	stq r1, r3
	add r1, r1, 8
	add r2, r2, PAGE_SIZE
	add r4, r4, 1
	cmp r4, EARLY_PMDS
	blt 2b@pcrel
	add r2, pc, early_pmd@pcrel
	shr r3, r2, PAGE_SHIFT
	shl r3, r3, _PAGE_PFN_SHIFT
	or r3, r3, _PAGE_TABLE
	add r1, pc, early_pud@pcrel
	stq r1, r3
	shr r3, r1, PAGE_SHIFT
	shl r3, r3, _PAGE_PFN_SHIFT
	or r3, r3, _PAGE_TABLE
	add r1, pc, trampoline_pg_dir@pcrel
	stq r1, r3
	stq [r1 + 512 * 8], r3

	/* Keep the original identity map.  For a kernel loaded at a
	 * different physical address, build a separate higher-half alias
	 * for the linked kernel range.  Do not shift the whole direct map.
	 * r6 flags this temporary eBoot mapping until .Lvirt.
	 */
	mov r6, 0
#ifdef CONFIG_RANDOMIZE_BASE
	/* An already-relocated KASLR image follows the original path. */
	add r1, pc, emex64_kaslr_offset@pcrel
	ldq r5, r1
	bz r5, .Leboot_check@pcrel
	b .Leboot_map_done@pcrel
#endif
.Leboot_check:
	add r7, pc, _text@pcrel
	mov r8, KERNEL_LOAD
	cmp r7, r8
	blt .Leboot_alias@pcrel
	cmp r8, r7
	blt .Leboot_alias@pcrel
	b .Leboot_map_done@pcrel

.Leboot_alias:
	and r5, r7, (PAGE_SIZE - 1)
	bz r5, .Leboot_align_link@pcrel
	b .Leboot_bad_map@pcrel
.Leboot_align_link:
	and r5, r8, (PAGE_SIZE - 1)
	bz r5, .Leboot_range@pcrel
	b .Leboot_bad_map@pcrel
.Leboot_range:
	add r5, pc, .Lvirt@pcrel
	cmp r5, EARLY_MAP
	blt .Leboot_copy@pcrel
	b .Leboot_bad_map@pcrel
.Leboot_copy:
	add r1, pc, early_high_pte@pcrel
	add r2, pc, early_pte@pcrel
	mov r3, (EARLY_PTES * 8)
	cpym r1, r2, r3
	add r9, pc, _end@pcrel
	shr r4, r8, PAGE_SHIFT
	shl r4, r4, 3
	add r1, pc, early_high_pte@pcrel
	add r1, r1, r4
.Leboot_patch_pte:
	cmp r7, r9
	blt .Leboot_patch_one@pcrel
	b .Leboot_high_pmd@pcrel
.Leboot_patch_one:
	cmp r8, EARLY_MAP
	blt .Leboot_patch_in_range@pcrel
	b .Leboot_bad_map@pcrel
.Leboot_patch_in_range:
	shr r3, r7, PAGE_SHIFT
	shl r3, r3, _PAGE_PFN_SHIFT
	or r3, r3, PTE_KERNEL
	stq r1, r3
	add r1, r1, 8
	add r7, r7, PAGE_SIZE
	add r8, r8, PAGE_SIZE
	b .Leboot_patch_pte@pcrel

.Leboot_high_pmd:
	add r1, pc, early_high_pmd@pcrel
	add r2, pc, early_high_pte@pcrel
	mov r4, 0
.Leboot_high_pmd_loop:
	shr r3, r2, PAGE_SHIFT
	shl r3, r3, _PAGE_PFN_SHIFT
	or r3, r3, _PAGE_TABLE
	stq r1, r3
	add r1, r1, 8
	add r2, r2, PAGE_SIZE
	add r4, r4, 1
	cmp r4, EARLY_PMDS
	blt .Leboot_high_pmd_loop@pcrel

	add r2, pc, early_high_pmd@pcrel
	shr r3, r2, PAGE_SHIFT
	shl r3, r3, _PAGE_PFN_SHIFT
	or r3, r3, _PAGE_TABLE
	add r1, pc, early_high_pud@pcrel
	stq r1, r3
	shr r3, r1, PAGE_SHIFT
	shl r3, r3, _PAGE_PFN_SHIFT
	or r3, r3, _PAGE_TABLE
	add r1, pc, trampoline_pg_dir@pcrel
	stq [r1 + 512 * 8], r3
	mov r6, 1
	b .Leboot_map_done@pcrel

.Leboot_bad_map:
	eboot_uart 0x0020000000008000, 69
.Leboot_bad_halt:
	hlt
	b .Leboot_bad_halt@pcrel
.Leboot_map_done:
	add r1, pc, early_mmio_pte@pcrel
	mov r2, 0
9:	shl r3, r2, _PAGE_PFN_SHIFT
	or r3, r3, PTE_MMIO
	stq r1, r3
	add r1, r1, 8
	add r2, r2, 1
	cmp r2, EMEX64_MMIO_PAGES
	blt 9b@pcrel
	add r2, pc, early_mmio_pte@pcrel
	shr r3, r2, PAGE_SHIFT
	shl r3, r3, _PAGE_PFN_SHIFT
	or r3, r3, _PAGE_TABLE
	add r1, pc, early_mmio_pmd@pcrel
	add r4, r1, EMEX64_MMIO_PMD * 8
	stq r4, r3
	shr r3, r1, PAGE_SHIFT
	shl r3, r3, _PAGE_PFN_SHIFT
	or r3, r3, _PAGE_TABLE
	add r1, pc, early_mmio_pud@pcrel
	add r4, r1, EMEX64_MMIO_PUD * 8
	stq r4, r3
	shr r3, r1, PAGE_SHIFT
	shl r3, r3, _PAGE_PFN_SHIFT
	or r3, r3, _PAGE_TABLE
	add r1, pc, trampoline_pg_dir@pcrel
	add r4, r1, EMEX64_MMIO_PGD * 8
	stq r4, r3
	shr r3, r1, PAGE_SHIFT
	shl r3, r3, 8
	or r3, r3, PTB_ON
	eboot_uart 0x0020000000008000, 67
	cmov CR_PTB, r3
	mov r1, .Lvirt
	b r1
.Lvirt:
	bz r6, .Leboot_normal_virt@pcrel
	eboot_uart (EMEX64_MMIO_VA + 0x8000), 68
.Leboot_probe_halt:
	hlt
	b .Leboot_probe_halt@pcrel
.Leboot_normal_virt:
	eboot_uart (EMEX64_MMIO_VA + 0x8000), 70
	mov sp, init_thread_union + THREAD_SIZE - 8
	mov fp, 0
	mov tp, init_task
	call_setup_traps
	eboot_uart (EMEX64_MMIO_VA + 0x8000), 71
#ifdef CONFIG_RANDOMIZE_BASE
	ldq r1, emex64_kaslr_offset
	bz r1, 7f@pcrel
	b 8f@pcrel
7:	mov r0, emex64_boot_info
	bl relocate_kernel@plt
	ldq r1, emex64_reloc_entry
	bz r1, 8f@pcrel
	ldq r0, emex64_reloc_info
	b r1
8:
#endif /* CONFIG_RANDOMIZE_BASE */
#ifdef CONFIG_EMEX64_PAC_KERNEL
	mov r1, 0
	cmov CR_KPAC, r1
	cmovb r1, CR_ISA
	shr r1, r1, 48
	and r1, r1, 1
	bz r1, 5f@pcrel
	rdrnd r1
	or r1, r1, 1
	cmov CR_KPAC, r1
	cmov CR_IAKEY, r1
	mov r1, PAC_KERNEL
	cmov CR_PAC, r1
5:
#endif
	eboot_uart (EMEX64_MMIO_VA + 0x8000), 72
	mov r0, emex64_boot_info
	bl setup_boot_info@plt
	eboot_uart (EMEX64_MMIO_VA + 0x8000), 73
	bl start_kernel@plt
3:	hlt
	b 3b@pcrel
END(_start)
ENTRY(secondary_start)
	mov r6, r0
	add r1, pc, trampoline_pg_dir@pcrel
	shr r3, r1, PAGE_SHIFT
	shl r3, r3, 8
	or r3, r3, PTB_ON
	cmov CR_PTB, r3
	mov r1, .Lsecondary_virt
	b r1
.Lsecondary_virt:
	ldq r1, secondary_ptb
	cmov CR_PTB, r1
	ldq sp, secondary_sp
	mov fp, 0
	ldq tp, secondary_task
	call_setup_traps
#ifdef CONFIG_EMEX64_PAC_KERNEL
	ldq r1, secondary_kpac
	cmov CR_KPAC, r1
	bz r1, 6f@pcrel
	cmov CR_IAKEY, r1
	mov r1, PAC_KERNEL
	cmov CR_PAC, r1
6:
#endif /* CONFIG_EMEX64_PAC_KERNEL */
	mov r0, r6
	bl emex64_secondary_entry@plt
4:	hlt
	b 4b@pcrel
END(secondary_start)
	__PAGE_ALIGNED_BSS
	.balign PAGE_SIZE
	.globl trampoline_pg_dir
trampoline_pg_dir:
	.space PAGE_SIZE
early_pud:
	.space PAGE_SIZE
early_pmd:
	.space PAGE_SIZE
early_pte:
	.space EARLY_PTES * 8
	.balign PAGE_SIZE
early_mmio_pud:
	.space PAGE_SIZE
early_mmio_pmd:
	.space PAGE_SIZE
early_mmio_pte:
	.space PAGE_SIZE

	.balign PAGE_SIZE
early_high_pud:
	.space PAGE_SIZE
early_high_pmd:
	.space PAGE_SIZE
early_high_pte:
	.space EARLY_PTES * 8
