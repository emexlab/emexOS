/* SPDX-License-Identifier: GPL-2.0 */

#ifndef _ASM_EMEX64_FUTEX_H
#define _ASM_EMEX64_FUTEX_H

#include <linux/futex.h>
#include <linux/uaccess.h>
#include <asm/asm-extable.h>
#include <asm/errno.h>

static inline int emex64_user_load64(u64 __user *uaddr, u64 *val)
{
	long err = 0;
	unsigned long v;
	__get_user_asm("ldq", v, uaddr, err);
	*val = v;
	return err;
}

static inline int emex64_user_cas64(u64 __user *uaddr, u64 *old, u64 new)
{
	long err = 0;
	unsigned long o = *old, before = *old;

	__asm__ __volatile__(
		"1:	cas %1, %3, %2\n"
		"2:\n"
		"	.pushsection .fixup, \"ax\"\n"
		"3:	mov %0, %4\n"
		"	b 2b\n"
		"	.popsection\n"
		_ASM_EXTABLE(1b, 3b)
		: "+r"(err), "+r"(o)
		: "r"(new), "m"(*uaddr), "i"(-EFAULT)
		: "memory");

	if(err)
	{
		return err;
	}

	*old = o;
	return o == before;
}

#define FUTEX_QUAD(uaddr)	((u64 __user *)((unsigned long)(uaddr) & ~7UL))
#define FUTEX_SHIFT(uaddr)	(((unsigned long)(uaddr) & 4) * 8)

static inline int futex_atomic_cmpxchg_inatomic(u32 *uval, u32 __user *uaddr, u32 oldval, u32 newval)
{
	u64 __user *q = FUTEX_QUAD(uaddr);
	unsigned int shift = FUTEX_SHIFT(uaddr);
	u64 cur, want;
	int ret;

	if(!access_ok(uaddr, sizeof(u32)))
	{
		return -EFAULT;
	}
	ret = emex64_user_load64(q, &cur);
	for(; !ret;)
	{
		u32 now = cur >> shift;

		if(now != oldval)
		{
			*uval = now;
			return 0;
		}
		want = (cur & ~(0xffffffffUL << shift)) | ((u64)newval << shift);
		ret = emex64_user_cas64(q, &cur, want);
		if(ret == 1)
		{
			*uval = oldval;
			return 0;
		}
	}
	return ret;
}

static inline int arch_futex_atomic_op_inuser(int op, u32 oparg, int *oval, u32 __user *uaddr)
{
	u64 __user *q = FUTEX_QUAD(uaddr);
	unsigned int shift = FUTEX_SHIFT(uaddr);
	u64 cur, want;
	u32 old, new;
	int ret;

	if(!access_ok(uaddr, sizeof(u32)))
	{
		return -EFAULT;
	}

	ret = emex64_user_load64(q, &cur);
	while(!ret)
	{
		old = cur >> shift;
		switch(op)
		{
			case FUTEX_OP_SET:
				new = oparg;
				break;
			case FUTEX_OP_ADD:
				new = old + oparg;
				break;
			case FUTEX_OP_OR:
				new = old | oparg;
				break;
			case FUTEX_OP_ANDN:
				new = old & ~oparg;
				break;
			case FUTEX_OP_XOR:
				new = old ^ oparg;
				break;
			default:
				return -ENOSYS;
		}
		want = (cur & ~(0xffffffffUL << shift)) | ((u64)new << shift);
		ret = emex64_user_cas64(q, &cur, want);
		if(ret == 1)
		{
			*oval = old;
			return 0;
		}
	}

	return ret;
}

#endif /* _ASM_EMEX64_FUTEX_H */
