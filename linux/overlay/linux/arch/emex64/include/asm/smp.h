/* SPDX-License-Identifier: GPL-2.0 */

#ifndef _ASM_EMEX64_SMP_H
#define _ASM_EMEX64_SMP_H

#include <linux/cpumask.h>
#include <linux/thread_info.h>

#define raw_smp_processor_id() (current_thread_info()->cpu)

void arch_send_call_function_single_ipi(int cpu);
void arch_send_call_function_ipi_mask(const struct cpumask *mask);

void smp_handle_ipi(void);
void emex64_secondary_entry(unsigned long cpu);

#ifdef CONFIG_HOTPLUG_CPU
int __cpu_disable(void);
static inline void __cpu_die(unsigned int cpu) {}
#endif /* CONFIG_HOTPLUG_CPU */

#endif /* _ASM_EMEX64_SMP_H */
