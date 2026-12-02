/* SPDX-License-Identifier: GPL-2.0 */

#ifndef _ASM_EMEX64_UACCESS_H
#define _ASM_EMEX64_UACCESS_H

#include <linux/compiler.h>
#include <linux/errno.h>
#include <linux/types.h>
#include <asm/extable.h>
#include <asm/asm-extable.h>
#include <asm-generic/access_ok.h>

#define __get_user_asm(insn, x, ptr, err)						\
do {															\
	unsigned long __gu_tmp;										\
	__asm__ __volatile__(										\
		"1:	" insn " %1, %2\n"									\
		"2:\n"													\
		"	.pushsection .fixup, \"ax\"\n"						\
		"3:	mov %0, %3\n"										\
		"	mov %1, 0\n"										\
		"	b 2b\n"												\
		"	.popsection\n"										\
		_ASM_EXTABLE(1b, 3b)									\
		: "+r"(err), "=&r"(__gu_tmp)							\
		: "m"(*(ptr)), "i"(-EFAULT));							\
	(x) = (__typeof__(x))__gu_tmp;								\
} while (0)

#define __put_user_asm(insn, x, ptr, err)						\
do {															\
	__asm__ __volatile__(										\
		"1:	" insn " %2, %1\n"									\
		"2:\n"													\
		"	.pushsection .fixup, \"ax\"\n"						\
		"3:	mov %0, %3\n"										\
		"	b 2b\n"												\
		"	.popsection\n"										\
		_ASM_EXTABLE(1b, 3b)									\
		: "+r"(err)												\
		: "r"((unsigned long)(x)), "m"(*(ptr)), "i"(-EFAULT)	\
		: "memory");											\
} while (0)

#define __get_user_nocheck(x, ptr, err)							\
do {															\
	switch(sizeof(*(ptr)))										\
	{															\
		case 1:													\
			__get_user_asm("ldb", x, ptr, err);					\
			break;												\
		case 2:													\
			__get_user_asm("ldw", x, ptr, err);					\
			break;												\
		case 4:													\
			__get_user_asm("ldd", x, ptr, err);					\
			break;												\
		case 8:													\
			__get_user_asm("ldq", x, ptr, err);					\
			break;												\
		default:												\
			BUILD_BUG();										\
	}															\
} while (0)

#define __put_user_nocheck(x, ptr, err)							\
do {															\
	switch(sizeof(*(ptr)))										\
	{															\
		case 1:													\
			__put_user_asm("stb", x, ptr, err);					\
			break;												\
		case 2:													\
			__put_user_asm("stw", x, ptr, err);					\
			break;												\
		case 4:													\
			__put_user_asm("std", x, ptr, err);					\
			break;												\
		case 8:													\
			__put_user_asm("stq", x, ptr, err);					\
			break;												\
		default:												\
			BUILD_BUG();										\
	}															\
} while (0)

#define __get_user(x, ptr)										\
({																\
	long __gu_err = 0;											\
	unsigned long __gu_val;										\
	__get_user_nocheck(__gu_val, (ptr), __gu_err);				\
	(x) = (__force __typeof__(*(ptr)))__gu_val;					\
	__gu_err;													\
})

#define get_user(x, ptr)										\
({																\
	const __typeof__(*(ptr)) __user *__gp = (ptr);				\
	might_fault();												\
	access_ok(__gp, sizeof(*__gp)) ? __get_user((x), __gp) : ((x) = (__force __typeof__(*(ptr)))0, -EFAULT);	\
})

#define __put_user(x, ptr)										\
({																\
	long __pu_err = 0;											\
	__typeof__(*(ptr)) __pu_val = (x);							\
	__put_user_nocheck(__pu_val, (ptr), __pu_err);				\
	__pu_err;													\
})

#define put_user(x, ptr)										\
({																\
	__typeof__(*(ptr)) __user *__pp = (ptr);					\
	might_fault();												\
	access_ok(__pp, sizeof(*__pp)) ? __put_user((x), __pp) : -EFAULT;	\
})

#define __get_kernel_nofault(dst, src, type, err_label)			\
do {															\
	long __kr_err = 0;											\
	unsigned long __kr_val;										\
	__get_user_nocheck(__kr_val, (type *)(src), __kr_err);		\
	*(type *)(dst) = (type)__kr_val;							\
	if(unlikely(__kr_err))										\
	{															\
		goto err_label;											\
	}															\
} while (0)

#define __put_kernel_nofault(dst, src, type, err_label)			\
do {															\
	long __kr_err = 0;											\
	__put_user_nocheck(*(type *)(src), (type *)(dst), __kr_err);\
	if (unlikely(__kr_err))										\
		goto err_label;											\
} while (0)

unsigned long __asm_copy_user(void *to, const void *from, unsigned long n);
unsigned long __asm_clear_user(void __user *to, unsigned long n);

static inline unsigned long raw_copy_from_user(void *to, const void __user *from, unsigned long n)
{
	return __asm_copy_user(to, (__force const void *)from, n);
}

static inline unsigned long raw_copy_to_user(void __user *to, const void *from, unsigned long n)
{
	return __asm_copy_user((__force void *)to, from, n);
}

static inline unsigned long __clear_user(void __user *to, unsigned long n)
{
	return __asm_clear_user(to, n);
}

static inline unsigned long clear_user(void __user *to, unsigned long n)
{
	might_fault();
	return access_ok(to, n) ? __clear_user(to, n) : n;
}

#define INLINE_COPY_FROM_USER
#define INLINE_COPY_TO_USER

extern long strncpy_from_user(char *dst, const char __user *src, long count);
extern long strnlen_user(const char __user *str, long n);

#endif /* _ASM_EMEX64_UACCESS_H */
