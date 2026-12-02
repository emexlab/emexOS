/* SPDX-License-Identifier: GPL-2.0 */

#ifndef _ASM_EMEX64_DELAY_H
#define _ASM_EMEX64_DELAY_H

extern unsigned long emex64_timer_freq;

void __delay(unsigned long cycles);
void __udelay(unsigned long usecs);
void __ndelay(unsigned long nsecs);
void __const_udelay(unsigned long xloops);

#define udelay(n)   __udelay(n)
#define ndelay(n)	__ndelay(n)

#endif /* _ASM_EMEX64_DELAY_H */
