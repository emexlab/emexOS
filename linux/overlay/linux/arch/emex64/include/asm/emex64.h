/* SPDX-License-Identifier: GPL-2.0 */

#ifndef _ASM_EMEX64_EMEX64_H
#define _ASM_EMEX64_EMEX64_H

#include <linux/const.h>

#define EMEX64_MMIO_PHYS		_AC(0x0020000000000000, UL)
#define EMEX64_MMIO_VA			_AC(0x001FFFFFFF800000, UL)
#define EMEX64_MMIO_PAGE		_AC(0x2000, UL)
#define EMEX64_MMIO_PAGES		32
#define EMEX64_MMIO_PGD			1023
#define EMEX64_MMIO_PUD			1023
#define EMEX64_MMIO_PMD			1023
#define EMEX64_MMIO(n)			(EMEX64_MMIO_VA + EMEX64_MMIO_PAGE * (n))
#define EMEX64_PHYS(va)			((va) - EMEX64_MMIO_VA + EMEX64_MMIO_PHYS)

/* MMIO Mappings */
#define EMEX64_IC				EMEX64_MMIO(0)
#define EMEX64_LAPIC			EMEX64_MMIO(1)
#define EMEX64_TIMER			EMEX64_MMIO(2)
#define EMEX64_RTC				EMEX64_MMIO(3)
#define EMEX64_UART				EMEX64_MMIO(4)
#define EMEX64_MC				EMEX64_MMIO(5)
#define EMEX64_PLATFORM			EMEX64_MMIO(6)
#define EMEX64_KBD				EMEX64_MMIO(7)
#define EMEX64_PCIE				EMEX64_MMIO(8)
#define EMEX64_IOAPIC			EMEX64_MMIO(9)
#define EMEX64_CPUID			EMEX64_MMIO(10)
#define EMEX64_NVRAM			EMEX64_MMIO(11)
#define EMEX64_NVRAM_BYTES		0x10000UL

#define EMEX64_ECAM_PHYS		(EMEX64_MMIO_PHYS + _AC(0x100000000, UL))
#define EMEX64_ECAM_SIZE		(_AC(32, UL) << 16)

/* Interrupt Controller */
#define IC_PENDING				0x00
#define IC_ENABLED				0x08
#define IC_CTRL					0x10
#define IC_ACK					0x20

/* Local APIC */
#define LAPIC_ID				0x00
#define LAPIC_VERSION			0x08
#define LAPIC_IPI_STATUS		0x10
#define LAPIC_ICR				0x18
#define LAPIC_START				0x20
#define LAPIC_ARG				0x28
#define LAPIC_RUNNING			0x30
#define LAPIC_TIMER_CTRL		0x40
#define LAPIC_TIMER_COUNT		0x48
#define LAPIC_TIMER_COMPARE		0x50
#define LAPIC_TIMER_STATUS		0x58
#define LAPIC_TIMER_FREQ		0x60
#define IPI_FIXED				0
#define IPI_INIT				1
#define IPI_STARTUP				2

/* Timers */
#define TIMER_CTRL				0x00
#define TIMER_COUNT				0x08
#define TIMER_COMPARE			0x10
#define TIMER_STATUS			0x18
#define TIMER_FREQ				0x20
#define TIMER_ENABLE			(1 << 0)
#define TIMER_IRQ_EN			(1 << 1)
#define TIMER_PERIODIC			(1 << 2)

/* I/O APIC */
#define IOAPIC_ROUTE(line)		(0x100 + 8 * (line))

/* Memory Controller */
#define MC_SIZE					0x00
#define MC_KTRR_SIZE			0x08
#define MC_KTRR_LOCKED			0x10
#define MC_KTRR_BASE			0x18

/* Interrupt Controller lines */
#define EMEX64_IRQ_TIMER		1
#define EMEX64_IRQ_UART			5
#define EMEX64_IRQ_KBD			6
#define EMEX64_IRQ_PCIE(dev)	(16 + (dev) % 16)
#define EMEX64_IC_LINES			64

#ifndef __ASSEMBLER__
static inline unsigned long emex64_read(unsigned long addr)
{
	return *(volatile unsigned long *)addr;
}

static inline void emex64_write(unsigned long addr, unsigned long v)
{
	*(volatile unsigned long *)addr = v;
}
#endif /* __ASSEMBLER__ */

/* CPU identity */
#define CPUID_VENDOR		0x00
#define CPUID_MODEL			0x08
#define CPUID_ISA			0x10
#define CPUID_FEATURES		0x18
#define CPUID_FEATURE_PAC	1
#define CPUID_BRAND			0x40
#define CPUID_BRAND_SIZE	64

#endif /* _ASM_EMEX64_EMEX64_H */
