/* SPDX-License-Identifier: GPL-2.0 */

#include <linux/delay.h>
#include <linux/export.h>
#include <linux/math64.h>
#include <linux/time64.h>
#include <linux/timex.h>

void __delay(unsigned long cycles)
{
	cycles_t start = get_cycles();
	while(get_cycles() - start < cycles)
	{
		cpu_relax();
	}
}
EXPORT_SYMBOL(__delay);

void __udelay(unsigned long usecs)
{
	__delay(mul_u64_u32_div(usecs, emex64_timer_freq, USEC_PER_SEC) + 1);
}
EXPORT_SYMBOL(__udelay);

void __ndelay(unsigned long nsecs)
{
	__delay(mul_u64_u32_div(nsecs, emex64_timer_freq, NSEC_PER_SEC) + 1);
}
EXPORT_SYMBOL(__ndelay);

void __const_udelay(unsigned long xloops)
{
	__delay(mul_u64_u32_shr(xloops, emex64_timer_freq, 32) + 1);
}
EXPORT_SYMBOL(__const_udelay);
