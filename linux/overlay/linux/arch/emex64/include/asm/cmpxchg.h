/* SPDX-License-Identifier: GPL-2.0 */

#ifndef _ASM_EMEX64_CMPXCHG_H
#define _ASM_EMEX64_CMPXCHG_H

#include <linux/build_bug.h>
#include <linux/compiler.h>

#define arch_xchg(ptr, x)									\
({															\
	__typeof__(*(ptr)) __x = (x);							\
	__atomic_exchange_n((ptr), __x, __ATOMIC_SEQ_CST);		\
})

#define arch_cmpxchg(ptr, o, n)																	\
({																								\
	__typeof__(*(ptr)) __o = (o);																\
	__typeof__(*(ptr)) __n = (n);																\
	__atomic_compare_exchange_n((ptr), &__o, __n, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);	\
	__o;																						\
})

#define arch_cmpxchg_local		arch_cmpxchg
#define arch_cmpxchg64			arch_cmpxchg
#define arch_cmpxchg64_local	arch_cmpxchg

#endif /* _ASM_EMEX64_CMPXCHG_H */
