/* SPDX-License-Identifier: GPL-2.0 */

#include <linux/clockchips.h>
#include <linux/clocksource.h>
#include <linux/delay.h>
#include <linux/init.h>
#include <linux/interrupt.h>
#include <linux/percpu.h>
#include <linux/rtc.h>
#include <linux/sched_clock.h>
#include <linux/timekeeping.h>
#include <asm/emex64.h>

unsigned long emex64_timer_freq = 1000000000;

static u64 emex64_read_count(void)
{
	u64 t;

	asm volatile ("rdtime %0" : "=r" (t) : : "memory");
	return t;
}

static u64 emex64_clocksource_read(struct clocksource *cs)
{
	return emex64_read_count();
}

static struct clocksource emex64_clocksource = {
	.name	= "emex64-timer",
	.rating	= 300,
	.read	= emex64_clocksource_read,
	.mask	= CLOCKSOURCE_MASK(64),
	.flags	= CLOCK_SOURCE_IS_CONTINUOUS,
	.vdso_clock_mode = VDSO_CLOCKMODE_ARCHTIMER,
};

static int lapic_timer_next(unsigned long delta, struct clock_event_device *ce)
{
	emex64_write(EMEX64_LAPIC + LAPIC_TIMER_CTRL, 0);
	emex64_write(EMEX64_LAPIC + LAPIC_TIMER_COUNT, 0);
	emex64_write(EMEX64_LAPIC + LAPIC_TIMER_COMPARE, delta ? delta : 1);
	emex64_write(EMEX64_LAPIC + LAPIC_TIMER_STATUS, ~0UL);
	emex64_write(EMEX64_LAPIC + LAPIC_TIMER_CTRL, TIMER_ENABLE | TIMER_IRQ_EN);
	return 0;
}

static int lapic_timer_shutdown(struct clock_event_device *ce)
{
	emex64_write(EMEX64_LAPIC + LAPIC_TIMER_CTRL, 0);
	emex64_write(EMEX64_LAPIC + LAPIC_TIMER_STATUS, ~0UL);
	return 0;
}

static DEFINE_PER_CPU(struct clock_event_device, lapic_clockevent);

void emex64_timer_interrupt(void)
{
	struct clock_event_device *ce = this_cpu_ptr(&lapic_clockevent);
	emex64_write(EMEX64_LAPIC + LAPIC_TIMER_STATUS, ~0UL);
	if(ce->event_handler)
	{
		ce->event_handler(ce);
	}
}

void emex64_clockevent_init(unsigned int cpu)
{
	struct clock_event_device *ce = per_cpu_ptr(&lapic_clockevent, cpu);
	ce->name = "emex64-lapic";
	ce->features = CLOCK_EVT_FEAT_ONESHOT;
	ce->rating = 300;
	ce->set_next_event = lapic_timer_next;
	ce->set_state_shutdown = lapic_timer_shutdown;
	ce->set_state_oneshot_stopped = lapic_timer_shutdown;
	ce->cpumask = cpumask_of(cpu);
	lapic_timer_shutdown(ce);
	clockevents_config_and_register(ce, emex64_timer_freq, 1, 0x7fffffff);
}

void read_persistent_clock64(struct timespec64 *ts)
{
	unsigned long r[6];
	int i;

	for(i = 0; i < 6; i++)
	{
		r[i] = emex64_read(EMEX64_RTC + 8 * i);
	}
	ts->tv_sec = mktime64(2000 + r[5], r[4], r[3], r[2], r[1], r[0]);
	ts->tv_nsec = 0;
}

void __init time_init(void)
{
	unsigned long f = emex64_read(EMEX64_LAPIC + LAPIC_TIMER_FREQ);
	if(f)
	{
		emex64_timer_freq = f;
	}

	emex64_write(EMEX64_TIMER + TIMER_CTRL, 0);
	emex64_write(EMEX64_TIMER + TIMER_STATUS, ~0UL);
	emex64_write(EMEX64_TIMER + TIMER_COUNT, 0);
	emex64_write(EMEX64_TIMER + TIMER_COMPARE, ~0UL);
	emex64_write(EMEX64_TIMER + TIMER_CTRL, TIMER_ENABLE);

	clocksource_register_hz(&emex64_clocksource, emex64_timer_freq);
	sched_clock_register(emex64_read_count, 64, emex64_timer_freq);
	lpj_fine = emex64_timer_freq / HZ;
	emex64_clockevent_init(smp_processor_id());
}
