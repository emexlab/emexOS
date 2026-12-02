/* SPDX-License-Identifier: GPL-2.0 */

#include <linux/linkage.h>
#include <asm/asm-offsets.h>
#include <asm/csr.h>
#include <asm/thread_info.h>

#define P(x)	(8 + (x))
#define R(n)	P(PT_R0 + 8 * (n))
#define ER(n)	P(PT_ER + 8 * (n))

	.text
	.balign 4
ENTRY(handle_exception)
	cswp CR_SCRATCH, tp
	bnz tp, .Lsave@pcrel
	cmovb tp, CR_SCRATCH
	stq [tp + TI_KERNEL_SP], sp
.Lsave:
	stq [tp + TI_USER_SP], sp
	ldq sp, [tp + TI_KERNEL_SP]
	sub sp, sp, PT_SIZE + 8

	stq [sp + R(0)], r0
	stq [sp + R(1)], r1
	stq [sp + R(2)], r2
	stq [sp + R(3)], r3
	stq [sp + R(4)], r4
	stq [sp + R(5)], r5
	stq [sp + R(6)], r6
	stq [sp + R(7)], r7
	stq [sp + R(8)], r8
	stq [sp + R(9)], r9
	stq [sp + P(PT_RR)], rr
	.irp n, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14
	stq [sp + ER(\n)], er\n
	.endr
	stq [sp + P(PT_FP)], fp
	stq [sp + P(PT_CF)], cf
	ldq r0, [tp + TI_USER_SP]
	stq [sp + P(PT_SP)], r0
	mov r0, 0
	cswp CR_SCRATCH, r0
	stq [sp + ER(15)], r0
	cmovb r0, CR_EPC
	stq [sp + P(PT_EPC)], r0
	cmovb r0, CR_STAT
	stq [sp + P(PT_STATUS)], r0
	cmovb r0, CR_CAUSE
	stq [sp + P(PT_CAUSE)], r0
	cmovb r0, CR_TVAL
	stq [sp + P(PT_TVAL)], r0
	mov r0, -1
	stq [sp + P(PT_ORIG_RR)], r0
#ifdef CONFIG_EMEX64_PAC_KERNEL
	cmovb r0, CR_KPAC
	bz r0, 1f@pcrel
	cmov CR_IAKEY, r0
1:
#endif /* CONFIG_EMEX64_PAC_KERNEL */

	add r0, sp, 8
	bl do_trap@plt

	.globl ret_from_exception
ret_from_exception:
	cmovb r0, CR_STAT
	and r0, r0, ~STAT_IE
	cmov CR_STAT, r0
#ifdef CONFIG_EMEX64_PAC_KERNEL
	add r0, sp, 8
	bl emex64_regs_auth@plt
#endif /* CONFIG_EMEX64_PAC_KERNEL */
	ldq r0, [sp + P(PT_STATUS)]
	and r1, r0, STAT_PEL
	bnz r1, .Lrestore@pcrel
	add r1, sp, PT_SIZE + 8
	stq [tp + TI_KERNEL_SP], r1
	cmov CR_SCRATCH, tp
#ifdef CONFIG_EMEX64_PAC_KERNEL
	cmovb r1, CR_KPAC
	bz r1, .Lrestore@pcrel
	ldq r1, [tp + TASK_THREAD_PAC_IA]
	cmov CR_IAKEY, r1
#endif /* CONFIG_EMEX64_PAC_KERNEL  */
.Lrestore:
	ldq r0, [sp + P(PT_EPC)]
	cmov CR_EPC, r0
	ldq r0, [sp + P(PT_STATUS)]
	and r0, r0, ~STAT_IE
	cmov CR_STAT, r0

	ldq cf, [sp + P(PT_CF)]
	ldq fp, [sp + P(PT_FP)]
	.irp n, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15
	ldq er\n, [sp + ER(\n)]
	.endr
	ldq rr, [sp + P(PT_RR)]
	ldq r1, [sp + R(1)]
	ldq r2, [sp + R(2)]
	ldq r3, [sp + R(3)]
	ldq r4, [sp + R(4)]
	ldq r5, [sp + R(5)]
	ldq r6, [sp + R(6)]
	ldq r7, [sp + R(7)]
	ldq r8, [sp + R(8)]
	ldq r9, [sp + R(9)]
	ldq r0, [sp + R(0)]
	ldq sp, [sp + P(PT_SP)]
	eret
END(handle_exception)

ENTRY(ret_from_fork)
	mov r0, rr
	add r1, sp, 8
	mov r2, r6
	mov r3, r7
	bl emex64_ret_from_fork@plt
	b ret_from_exception
END(ret_from_fork)

.macro fpu_save base
	.irp n, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15
	stq [\base + THREAD_FREGS + 8 * \n], fr\n
	.endr
	mov r3, fpc
	stq [\base + THREAD_FPC], r3
.endm

.macro fpu_restore base
	.irp n, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15
	ldq fr\n, [\base + THREAD_FREGS + 8 * \n]
	.endr
	ldq r3, [\base + THREAD_FPC]
	mov fpc, r3
.endm

ENTRY(__switch_to)
	add r2, r0, TASK_THREAD
	stq [r2 + THREAD_SP], sp
	stq [r2 + THREAD_FP], fp
	stq [r2 + THREAD_S + 0], r6
	stq [r2 + THREAD_S + 8], r7
	stq [r2 + THREAD_S + 16], r8
	stq [r2 + THREAD_S + 24], r9
	stq [r2 + THREAD_S + 32], er8
	stq [r2 + THREAD_S + 40], er9
	stq [r2 + THREAD_S + 48], er10
	stq [r2 + THREAD_S + 56], er11
	stq [r2 + THREAD_S + 64], er12
	stq [r2 + THREAD_S + 72], er13
	stq [r2 + THREAD_S + 80], er14
	fpu_save r2

	add r2, r1, TASK_THREAD
	fpu_restore r2
	ldq r6, [r2 + THREAD_S + 0]
	ldq r7, [r2 + THREAD_S + 8]
	ldq r8, [r2 + THREAD_S + 16]
	ldq r9, [r2 + THREAD_S + 24]
	ldq er8, [r2 + THREAD_S + 32]
	ldq er9, [r2 + THREAD_S + 40]
	ldq er10, [r2 + THREAD_S + 48]
	ldq er11, [r2 + THREAD_S + 56]
	ldq er12, [r2 + THREAD_S + 64]
	ldq er13, [r2 + THREAD_S + 72]
	ldq er14, [r2 + THREAD_S + 80]
	ldq sp, [r2 + THREAD_SP]
	ldq fp, [r2 + THREAD_FP]
	mov tp, r1
	mov rr, r0
	ret
END(__switch_to)

ENTRY(emex64_fpu_save)
	fpu_save r0
	ret
END(emex64_fpu_save)

ENTRY(emex64_fpu_restore)
	fpu_restore r0
	ret
END(emex64_fpu_restore)
