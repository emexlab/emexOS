/* SPDX-License-Identifier: GPL-2.0 */

#include <linux/init.h>
#include <linux/linkage.h>
#include <asm/asm-offsets.h>
#include <asm/csr.h>
#include <asm/emex64.h>
#include <asm/page.h>
#include <asm/pgtable-bits.h>
#include <asm/thread_info.h>

#define EARLY_PTES						(EARLY_MAP >> PAGE_SHIFT)
#define EARLY_PMDS						(EARLY_PTES / 1024)
#define EARLY_POOL_PAGES				128
#define EARLY_INDEX_MASK				1023
#define EARLY_PUD_SHIFT					33
#define EARLY_PMD_SHIFT					23
#define EARLY_PGD_SHIFT					43
#define PTE_KERNEL						(_PAGE_PRESENT | _PAGE_ACCESSED | _PAGE_DIRTY | _PAGE_READ | _PAGE_WRITE | _PAGE_EXEC)
#define PTE_MMIO						(_PAGE_PRESENT | _PAGE_ACCESSED | _PAGE_DIRTY | _PAGE_READ | _PAGE_WRITE | _PAGE_MMIO)

#define EMEX64_PAGE_SIZE				0x2000UL
#define EMEX64_MMIO_BASE				0x0020000000000000UL
#define NVRAM_REG_AP_NONCE_GENERATOR	(EMEX64_MMIO_BASE + EMEX64_PAGE_SIZE * 11) + 0x10050

.macro call_setup_traps
	mov r1, 0
	cmov CR_SCRATCH, r1
	add r1, pc, handle_exception@pcrel
	cmov CR_TVEC, r1
	mov r1, STAT_TRAPS
	cmov CR_STAT, r1
.endm
	__HEAD
ENTRY(_start)
	/* rotate ApNonce generator value (on r3, r1 and r2 are the header) */
	rdrnd r3
	stq NVRAM_REG_AP_NONCE_GENERATOR, r3

	/* copy optional eBoot handoff before clobbering r1 */
	bz r1, .Leboot_info_done@pcrel

	/* checking magic of eboot_info header */
	ldq r2, r1
	cmp r2, 0x4F464E49544F4245
	bne .Leboot_info_done@pcrel

	/* checking version of eboot_info header */
	ldq r2, [r1 + 8]
	cmp r2, 2					/* v1 doesn't exist anymore */
	blt .Leboot_info_done@pcrel

	/* copying eboot_info */
	add r2, pc, emex64_eboot_info@pcrel
    cpym r2, r1, 240

.Leboot_info_done:
	add r1, pc, emex64_boot_info@pcrel
	mov r2, 512

	ldq r3, [r0 + 8]
	cmp r3, 6
	blt .Lbootinfo_copy@pcrel

	mov r2, 528

.Lbootinfo_copy:
    cpym r1, r0, r2
#ifdef CONFIG_RANDOMIZE_BASE
#error "Native eBoot bootstrap requires kernel side KASLR disabled"
#endif
#ifdef CONFIG_RELOCATABLE
	add r7, pc, _text@pcrel
	mov r8, KERNEL_LOAD
	sub r8, r7, r8
	bz r8, .Lfixups_done@pcrel
	add r9, pc, _end@pcrel
	sub r9, r9, r7
	mov r6, PAGE_OFFSET + KERNEL_LOAD
	add r1, pc, __rela_dyn_start@pcrel
	add r2, pc, __rela_dyn_end@pcrel
.Lrela_next:
	cmp r1, r2
	be .Lrelr_begin@pcrel
	ldq r3, [r1 + 8]
	bz r3, .Lrela_skip@pcrel
	cmp r3, 10	/* R_EMEX64_RELATIVE */
	bne .Leboot_bad_map@pcrel
	ldq r3, r1
	cmp r3, r6
	blt .Leboot_bad_map@pcrel
	sub r3, r3, r6
	add r4, r3, 8
	cmp r9, r4
	blt .Leboot_bad_map@pcrel
	add r3, r3, r7
	ldq r4, [r1 + 16]
	add r4, r4, r8
	stq r3, r4
.Lrela_skip:
	add r1, r1, 24
	b .Lrela_next@pcrel
.Lrelr_begin:
	add r1, pc, __relr_dyn_start@pcrel
	add r2, pc, __relr_dyn_end@pcrel
	mov r5, 0
.Lrelr_next:
	cmp r1, r2
	be .Lfixups_done@pcrel
	ldq r3, r1
	add r1, r1, 8
	and r4, r3, 1
	bz r4, .Lrelr_address@pcrel
	/* Bitmap entries describe the following 63 words. */
	shr r3, r3, 1
	mov r0, 63
.Lrelr_bitmap:
	and r4, r3, 1
	bz r4, .Lrelr_advance@pcrel
	cmp r5, r6
	blt .Leboot_bad_map@pcrel
	sub r4, r5, r6
	add r4, r4, 8
	cmp r9, r4
	blt .Leboot_bad_map@pcrel
	sub r4, r4, 8
	add r4, r4, r7
	push r9
	ldq r9, r4
	add r9, r9, r8
	stq r4, r9
	pop r9
.Lrelr_advance:
	add r5, r5, 8
	shr r3, r3, 1
	sub r0, r0, 1
	bz r0, .Lrelr_next@pcrel
	b .Lrelr_bitmap@pcrel
.Lrelr_address:
	mov r5, r3
	cmp r5, r6
	blt .Leboot_bad_map@pcrel
	sub r4, r5, r6
	add r4, r4, 8
	cmp r9, r4
	blt .Leboot_bad_map@pcrel
	sub r4, r4, 8
	add r4, r4, r7
	push r9
	ldq r9, r4
	add r9, r9, r8
	stq r4, r9
	pop r9
	add r5, r5, 8
	b .Lrelr_next@pcrel
.Lfixups_done:
#endif /* CONFIG_RELOCATABLE */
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
	add r7, pc, _text@pcrel
	add r9, pc, _end@pcrel
	and r3, r7, (PAGE_SIZE - 1)
	bz r3, .Lkernel_sparse_start@pcrel
	b .Leboot_bad_map@pcrel
.Lkernel_sparse_start:
	add r4, pc, early_table_pool@pcrel
	add r5, pc, early_table_pool_end@pcrel
.Lkernel_sparse_page:
	cmp r7, r9
	blt .Lkernel_sparse_one@pcrel
	b .Leboot_map_done@pcrel
.Lkernel_sparse_one:
	shr r3, r7, EARLY_PGD_SHIFT
	bz r3, .Lkernel_pud@pcrel
	b .Leboot_bad_map@pcrel
.Lkernel_pud:
	add r6, pc, early_pud@pcrel
	shr r2, r7, EARLY_PUD_SHIFT
	and r2, r2, EARLY_INDEX_MASK
	shl r2, r2, 3
	add r6, r6, r2
	ldq r3, r6
	bz r3, .Lkernel_new_pmd@pcrel
	shr r3, r3, _PAGE_PFN_SHIFT
	shl r1, r3, PAGE_SHIFT
	b .Lkernel_pmd@pcrel
.Lkernel_new_pmd:
	cmp r4, r5
	be .Leboot_bad_map@pcrel
	mov r1, r4
	add r4, r4, PAGE_SIZE
	shr r3, r1, PAGE_SHIFT
	shl r3, r3, _PAGE_PFN_SHIFT
	or r3, r3, _PAGE_TABLE
	stq r6, r3
.Lkernel_pmd:
	shr r2, r7, EARLY_PMD_SHIFT
	and r2, r2, EARLY_INDEX_MASK
	shl r2, r2, 3
	add r6, r1, r2
	ldq r3, r6
	bz r3, .Lkernel_new_pte@pcrel
	shr r3, r3, _PAGE_PFN_SHIFT
	shl r1, r3, PAGE_SHIFT
	b .Lkernel_pte@pcrel
.Lkernel_new_pte:
	cmp r4, r5
	be .Leboot_bad_map@pcrel
	mov r1, r4
	add r4, r4, PAGE_SIZE
	shr r3, r1, PAGE_SHIFT
	shl r3, r3, _PAGE_PFN_SHIFT
	or r3, r3, _PAGE_TABLE
	stq r6, r3
.Lkernel_pte:
	shr r2, r7, PAGE_SHIFT
	and r3, r2, EARLY_INDEX_MASK
	shl r3, r3, 3
	add r1, r1, r3
	shl r2, r2, _PAGE_PFN_SHIFT
	or r2, r2, PTE_KERNEL
	stq r1, r2
	add r7, r7, PAGE_SIZE
	b .Lkernel_sparse_page@pcrel

.Leboot_bad_map:
	hlt
	b .Leboot_bad_map@pcrel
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
	cmov CR_PTB, r3
	add r1, pc, .Lvirt@pcrel
	mov r2, PAGE_OFFSET
	add r1, r1, r2
	b r1
.Lvirt:
    add sp, pc, init_thread_union@pcrel
	add sp, sp, THREAD_SIZE - 8
	mov fp, 0
	add tp, pc, init_task@pcrel
	call_setup_traps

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
	add r0, pc, emex64_boot_info@pcrel
	bl setup_boot_info@plt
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
	add r1, pc, .Lsecondary_virt@pcrel
	mov r2, PAGE_OFFSET
	add r1, r1, r2
	b r1
.Lsecondary_virt:
	add r1, pc, secondary_ptb@pcrel
	ldq r1, r1
	cmov CR_PTB, r1
	add r1, pc, secondary_sp@pcrel
	ldq sp, r1
	mov fp, 0
	add r1, pc, secondary_task@pcrel
	ldq tp, r1
	call_setup_traps
#ifdef CONFIG_EMEX64_PAC_KERNEL
	add r1, pc, secondary_kpac@pcrel
	ldq r1, r1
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
early_table_pool:
	.space EARLY_POOL_PAGES * PAGE_SIZE
early_table_pool_end:
