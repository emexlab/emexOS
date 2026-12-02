/* SPDX-License-Identifier: GPL-2.0 */

#ifndef __ASM_VDSO_GETTIMEOFDAY_H
#define __ASM_VDSO_GETTIMEOFDAY_H

#ifndef __ASSEMBLER__

#include <asm/unistd.h>
#include <uapi/linux/time.h>

#define VDSO_HAS_CLOCK_GETRES	1
#define VDSO_HAS_TIME			1

static __always_inline int gettimeofday_fallback(struct __kernel_old_timeval *_tv, struct timezone *_tz)
{
	register long rr asm("rr") = __NR_gettimeofday;
	register struct __kernel_old_timeval *tv asm("r0") = _tv;
	register struct timezone *tz asm("r1") = _tz;
	asm volatile ("svc" : "+r" (rr) : "r" (tv), "r" (tz) : "memory");
	return rr;
}

static __always_inline long clock_gettime_fallback(clockid_t _clkid, struct __kernel_timespec *_ts)
{
	register long rr asm("rr") = __NR_clock_gettime;
	register long clkid asm("r0") = _clkid;
	register struct __kernel_timespec *ts asm("r1") = _ts;
	asm volatile ("svc" : "+r" (rr) : "r" (clkid), "r" (ts) : "memory");
	return rr;
}

static __always_inline int clock_getres_fallback(clockid_t _clkid, struct __kernel_timespec *_ts)
{
	register long rr asm("rr") = __NR_clock_getres;
	register long clkid asm("r0") = _clkid;
	register struct __kernel_timespec *ts asm("r1") = _ts;
	asm volatile ("svc" : "+r" (rr) : "r" (clkid), "r" (ts) : "memory");
	return rr;
}

static __always_inline u64 __arch_get_hw_counter(s32 clock_mode, const struct vdso_time_data *vd)
{
	u64 t;
	asm volatile ("rdtime %0" : "=r" (t) : : "memory");
	return t;
}

#endif /* !__ASSEMBLER__ */

#endif /* __ASM_VDSO_GETTIMEOFDAY_H */
