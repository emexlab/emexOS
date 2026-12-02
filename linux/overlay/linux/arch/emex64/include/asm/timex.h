/* SPDX-License-Identifier: GPL-2.0 */

#ifndef _ASM_EMEX64_TIMEX_H
#define _ASM_EMEX64_TIMEX_H

#include <asm/emex64.h>

typedef unsigned long cycles_t;

static inline cycles_t get_cycles(void)
{
	return emex64_read(EMEX64_TIMER + TIMER_COUNT);
}
#define get_cycles get_cycles

#define CLOCK_TICK_RATE	1000000000

#include <asm-generic/timex.h>

#endif /* _ASM_EMEX64_TIMEX_H */
