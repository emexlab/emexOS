/* SPDX-License-Identifier: GPL-2.0 */

#include <linux/cpu.h>
#include <linux/delay.h>
#include <linux/interrupt.h>
#include <linux/irq.h>
#include <linux/kernel_stat.h>
#include <linux/sched.h>
#include <linux/sched/hotplug.h>
#include <linux/sched/mm.h>
#include <linux/sched/task_stack.h>
#include <linux/seq_file.h>
#include <linux/smp.h>
#include <asm/csr.h>
#include <asm/emex64.h>
#include <asm/mmu_context.h>
#include <asm/pgtable.h>
#include <asm/setup.h>

enum ipi_msg {
	IPI_RESCHEDULE,
	IPI_CALL_FUNC,
	IPI_CPU_STOP,
	IPI_MAX
};

static DEFINE_PER_CPU(unsigned long, ipi_pending);
static unsigned long ipi_counts[NR_CPUS][IPI_MAX];

unsigned long secondary_ptb;
unsigned long secondary_sp;
unsigned long secondary_task;
unsigned long secondary_kpac;

extern char secondary_start[];
void emex64_clockevent_init(unsigned int cpu);

void __init smp_init_cpus(void)
{
	unsigned int cores = emex64_board.cores;
	unsigned int i;

	if(cores > NR_CPUS)
	{
		cores = NR_CPUS;
	}

	for(i = 0; i < cores; i++)
	{
		set_cpu_possible(i, true);
		set_cpu_present(i, true);
	}
}

void __init smp_prepare_boot_cpu(void)
{
}

void __init smp_prepare_cpus(unsigned int max_cpus)
{
}

static void send_ipi(int cpu, enum ipi_msg msg)
{
	set_bit(msg, per_cpu_ptr(&ipi_pending, cpu));
	smp_mb();
	emex64_write(EMEX64_LAPIC + LAPIC_ICR, cpu | (IPI_FIXED << 8));
}

static void send_ipi_mask(const struct cpumask *mask, enum ipi_msg msg)
{
	int cpu;

	for_each_cpu(cpu, mask)
	{
		send_ipi(cpu, msg);
	}
}

void arch_smp_send_reschedule(int cpu)
{
	send_ipi(cpu, IPI_RESCHEDULE);
}

void arch_send_call_function_single_ipi(int cpu)
{
	send_ipi(cpu, IPI_CALL_FUNC);
}

void arch_send_call_function_ipi_mask(const struct cpumask *mask)
{
	send_ipi_mask(mask, IPI_CALL_FUNC);
}

static void stop_this_cpu(void)
{
	set_cpu_online(smp_processor_id(), false);
	local_irq_disable();
	for(;;)
	{
		__asm__ __volatile__("hlt");
	}
}

void smp_send_stop(void)
{
	struct cpumask targets;

	cpumask_copy(&targets, cpu_online_mask);
	cpumask_clear_cpu(smp_processor_id(), &targets);
	send_ipi_mask(&targets, IPI_CPU_STOP);
}

void smp_handle_ipi(void)
{
	unsigned int cpu = smp_processor_id();
	unsigned long *pending = this_cpu_ptr(&ipi_pending);
	unsigned long ops;

	emex64_write(EMEX64_LAPIC + LAPIC_IPI_STATUS, 1);
	while((ops = xchg(pending, 0)) != 0)
	{
		if(ops & BIT(IPI_RESCHEDULE))
		{
			ipi_counts[cpu][IPI_RESCHEDULE]++;
			scheduler_ipi();
		}
		if(ops & BIT(IPI_CALL_FUNC))
		{
			ipi_counts[cpu][IPI_CALL_FUNC]++;
			generic_smp_call_function_interrupt();
		}
		if(ops & BIT(IPI_CPU_STOP))
		{
			ipi_counts[cpu][IPI_CPU_STOP]++;
			stop_this_cpu();
		}
	}
}

int arch_show_interrupts(struct seq_file *p, int prec)
{
	static const char * const names[IPI_MAX] = {
		"Rescheduling interrupts",
		"Function call interrupts",
		"CPU stop interrupts",
	};
	unsigned int cpu, i;

	for(i = 0; i < IPI_MAX; i++)
	{
		seq_printf(p, "%*s%u:%s", prec - 1, "IPI", i, prec >= 4 ? " " : "");
		for_each_online_cpu(cpu)
		{
			seq_printf(p, "%10lu ", ipi_counts[cpu][i]);
		}
		seq_printf(p, " %s\n", names[i]);
	}
	return 0;
}

static DECLARE_COMPLETION(cpu_running);

int __cpu_up(unsigned int cpu, struct task_struct *idle)
{
	task_thread_info(idle)->cpu = cpu;
	secondary_ptb = emex64_ptb(swapper_pg_dir);
	secondary_sp = (unsigned long)task_stack_page(idle) + THREAD_SIZE - 8;
	secondary_task = (unsigned long)idle;
#ifdef CONFIG_EMEX64_PAC_KERNEL
	secondary_kpac = csr_read(CR_KPAC);
#endif /* CONFIG_EMEX64_PAC_KERNEL */
	smp_mb();

	emex64_write(EMEX64_LAPIC + LAPIC_START, __pa_symbol(secondary_start));
	emex64_write(EMEX64_LAPIC + LAPIC_ARG, cpu);
	emex64_write(EMEX64_LAPIC + LAPIC_ICR, cpu | (IPI_STARTUP << 8));

	if(!wait_for_completion_timeout(&cpu_running, msecs_to_jiffies(1000)))
	{
		secondary_kpac = 0;
		pr_err("CPU%u: did not come up\n", cpu);
		return -EIO;
	}
	secondary_kpac = 0;
	return cpu_online(cpu) ? 0 : -EIO;
}

asmlinkage void emex64_secondary_entry(unsigned long cpu)
{
	struct mm_struct *mm = &init_mm;

	mmgrab(mm);
	current->active_mm = mm;
	cpumask_set_cpu(cpu, mm_cpumask(mm));

	notify_cpu_starting(cpu);
	emex64_pac_enable_cpu();
	emex64_clockevent_init(cpu);
	set_cpu_online(cpu, true);
	complete(&cpu_running);

	local_irq_enable();
	cpu_startup_entry(CPUHP_AP_ONLINE_IDLE);
}

void __init smp_cpus_done(unsigned int max_cpus)
{
	pr_info("SMP: %u CPUs online\n", num_online_cpus());
}

#ifdef CONFIG_HOTPLUG_CPU

bool arch_cpu_is_hotpluggable(int cpu)
{
	return cpu != 0;
}

int __cpu_disable(void)
{
	unsigned int cpu = smp_processor_id();

	if(cpu == 0)
	{
		return -EBUSY;
	}

	set_cpu_online(cpu, false);
	irq_migrate_all_off_this_cpu();
	return 0;
}

void __noreturn arch_cpu_idle_dead(void)
{
	idle_task_exit();
	cpuhp_ap_report_dead();
	local_irq_disable();
	for(;;)
	{
		__asm__ __volatile__("hlt");
	}
}

void arch_cpuhp_cleanup_dead_cpu(unsigned int cpu)
{
	unsigned long timeout = jiffies + msecs_to_jiffies(1000);

	emex64_write(EMEX64_LAPIC + LAPIC_ICR, cpu | (IPI_INIT << 8));
	while(emex64_read(EMEX64_LAPIC + LAPIC_RUNNING) & BIT(cpu))
	{
		if(time_after(jiffies, timeout))
		{
			pr_err("CPU%u: did not stop\n", cpu);
			return;
		}
		cpu_relax();
	}

	pr_info("CPU%u: off\n", cpu);
}

#endif /* CONFIG_HOTPLUG_CPU */
