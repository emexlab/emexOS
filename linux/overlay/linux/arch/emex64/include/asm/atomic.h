/* SPDX-License-Identifier: GPL-2.0 */

#ifndef _ASM_EMEX64_ATOMIC_H
#define _ASM_EMEX64_ATOMIC_H

#include <linux/types.h>
#include <asm/barrier.h>
#include <asm/cmpxchg.h>

#define ATOMIC64_INIT(i)	{ (i) }

#define arch_atomic_read(v)		READ_ONCE((v)->counter)
#define arch_atomic_set(v, i)	WRITE_ONCE(((v)->counter), (i))
#define arch_atomic64_read(v)	READ_ONCE((v)->counter)
#define arch_atomic64_set(v, i)	WRITE_ONCE(((v)->counter), (i))

#define EMEX64_ATOMIC_OP(op, builtin, prefix, type)						\
static inline void arch_##prefix##_##op(type i, prefix##_t *v)			\
{																		\
	__atomic_##builtin(&v->counter, i, __ATOMIC_RELAXED);				\
}																		\
static inline type arch_##prefix##_fetch_##op(type i, prefix##_t *v)	\
{																		\
	return __atomic_##builtin(&v->counter, i, __ATOMIC_SEQ_CST);		\
}

#define EMEX64_ATOMIC_RETURN(op, builtin, prefix, type)					\
static inline type arch_##prefix##_##op##_return(type i, prefix##_t *v)	\
{																		\
	return __atomic_##builtin(&v->counter, i, __ATOMIC_SEQ_CST);		\
}

#define EMEX64_ATOMICS(prefix, type)									\
	EMEX64_ATOMIC_OP(add, fetch_add, prefix, type)						\
	EMEX64_ATOMIC_OP(sub, fetch_sub, prefix, type)						\
	EMEX64_ATOMIC_OP(and, fetch_and, prefix, type)						\
	EMEX64_ATOMIC_OP(or, fetch_or, prefix, type)						\
	EMEX64_ATOMIC_OP(xor, fetch_xor, prefix, type)						\
	EMEX64_ATOMIC_RETURN(add, add_fetch, prefix, type)					\
	EMEX64_ATOMIC_RETURN(sub, sub_fetch, prefix, type)

EMEX64_ATOMICS(atomic, int)
EMEX64_ATOMICS(atomic64, s64)

#define arch_atomic_add_return		arch_atomic_add_return
#define arch_atomic_sub_return		arch_atomic_sub_return
#define arch_atomic_fetch_add		arch_atomic_fetch_add
#define arch_atomic_fetch_sub		arch_atomic_fetch_sub
#define arch_atomic_fetch_and		arch_atomic_fetch_and
#define arch_atomic_fetch_or		arch_atomic_fetch_or
#define arch_atomic_fetch_xor		arch_atomic_fetch_xor
#define arch_atomic64_add_return	arch_atomic64_add_return
#define arch_atomic64_sub_return	arch_atomic64_sub_return
#define arch_atomic64_fetch_add		arch_atomic64_fetch_add
#define arch_atomic64_fetch_sub		arch_atomic64_fetch_sub
#define arch_atomic64_fetch_and		arch_atomic64_fetch_and
#define arch_atomic64_fetch_or		arch_atomic64_fetch_or
#define arch_atomic64_fetch_xor		arch_atomic64_fetch_xor

#define arch_atomic_xchg(v, n)			arch_xchg(&(v)->counter, (n))
#define arch_atomic_cmpxchg(v, o, n)	arch_cmpxchg(&(v)->counter, (o), (n))
#define arch_atomic64_xchg(v, n)		arch_xchg(&(v)->counter, (n))
#define arch_atomic64_cmpxchg(v, o, n)	arch_cmpxchg(&(v)->counter, (o), (n))

#endif
