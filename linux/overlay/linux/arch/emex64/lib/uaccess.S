/* SPDX-License-Identifier: GPL-2.0 */

#include <linux/export.h>
#include <linux/linkage.h>
#include <asm/asm-extable.h>

#define U(insn, ...)	9: insn __VA_ARGS__ %% _ASM_EXTABLE(9b, .Lfault)
	.text

ENTRY(__asm_copy_user)
1:	cmp r2, 8
	blt 2f@pcrel
	U(ldq, r3, r1)
	U(stq, r0, r3)
	add r0, r0, 8
	add r1, r1, 8
	sub r2, r2, 8
	b 1b@pcrel
2:	bz r2, 3f@pcrel
	U(ldb, r3, r1)
	U(stb, r0, r3)
	add r0, r0, 1
	add r1, r1, 1
	sub r2, r2, 1
	b 2b@pcrel
3:	mov rr, 0
	ret
.Lfault:
	mov rr, r2
	ret
END(__asm_copy_user)
EXPORT_SYMBOL(__asm_copy_user)

ENTRY(__asm_clear_user)
	mov r2, r1
1:	cmp r2, 8
	blt 2f@pcrel
	U(stq, r0, 0)
	add r0, r0, 8
	sub r2, r2, 8
	b 1b@pcrel
2:	bz r2, 3f@pcrel
	U(stb, r0, 0)
	add r0, r0, 1
	sub r2, r2, 1
	b 2b@pcrel
3:	mov rr, 0
	ret
END(__asm_clear_user)
EXPORT_SYMBOL(__asm_clear_user)
