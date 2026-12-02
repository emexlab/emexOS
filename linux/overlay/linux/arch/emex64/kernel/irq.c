/* SPDX-License-Identifier: GPL-2.0 */

#include <linux/interrupt.h>
#include <linux/irq.h>
#include <linux/irqchip.h>
#include <linux/kernel_stat.h>
#include <linux/seq_file.h>
#include <linux/smp.h>
#include <linux/spinlock.h>
#include <asm/csr.h>
#include <asm/emex64.h>

void emex64_timer_interrupt(void);

static DEFINE_RAW_SPINLOCK(ic_lock);

static void ic_set_enabled(unsigned int line, bool on)
{
	unsigned long flags, en;

	raw_spin_lock_irqsave(&ic_lock, flags);
	en = emex64_read(EMEX64_IC + IC_ENABLED);
	if(on)
	{
		en |= 1UL << line;
	}
	else
	{
		en &= ~(1UL << line);
	}
	emex64_write(EMEX64_IC + IC_ENABLED, en);
	raw_spin_unlock_irqrestore(&ic_lock, flags);
}

static void ic_mask(struct irq_data *d)
{
	ic_set_enabled(d->irq, false);
}

static void ic_unmask(struct irq_data *d)
{
	ic_set_enabled(d->irq, true);
}

static void ic_ack(struct irq_data *d)
{
	emex64_write(EMEX64_IC + IC_ACK, d->irq);
}

#ifdef CONFIG_SMP
static int ic_set_affinity(struct irq_data *d, const struct cpumask *mask, bool force)
{
	unsigned int cpu = cpumask_any_and(mask, cpu_online_mask);

	if(cpu >= nr_cpu_ids)
	{
		return -EINVAL;
	}
	emex64_write(EMEX64_IOAPIC + IOAPIC_ROUTE(d->irq), cpu);
	irq_data_update_effective_affinity(d, cpumask_of(cpu));
	return IRQ_SET_MASK_OK_DONE;
}
#endif /* CONFIG_SMP */

static struct irq_chip emex64_ic_chip = {
	.name				= "emex64-ic",
	.irq_mask			= ic_mask,
	.irq_unmask			= ic_unmask,
	.irq_ack			= ic_ack,
	.flags				= IRQCHIP_SKIP_SET_WAKE,
#ifdef CONFIG_SMP
	.irq_set_affinity	= ic_set_affinity,
#endif /* CONFIG_SMP */
};

void __init init_IRQ(void)
{
	unsigned int i;

	emex64_write(EMEX64_IC + IC_CTRL, 0);
	emex64_write(EMEX64_IC + IC_ENABLED, 0);
	emex64_write(EMEX64_IC + IC_PENDING, ~0UL);
	for(i = 0; i < EMEX64_IC_LINES; i++)
	{
		emex64_write(EMEX64_IOAPIC + IOAPIC_ROUTE(i), 0);
		irq_set_chip_and_handler(i, &emex64_ic_chip, handle_edge_irq);
	}
	emex64_write(EMEX64_IC + IC_CTRL, 1);
}

void emex64_handle_irq(struct pt_regs *regs, unsigned int cause)
{
	struct pt_regs *old = set_irq_regs(regs);

	irq_enter_rcu();
	if(cause == IRQ_LTIMER)
	{
		emex64_timer_interrupt();
	}
	else if(cause == IRQ_IPI)
	{
#ifdef CONFIG_SMP
		smp_handle_ipi();
#endif /* CONFIG_SMP */
	}
	else if(cause < EMEX64_IC_LINES)
	{
		generic_handle_irq(cause);
	}
	else
	{
		pr_warn_ratelimited("emex64: interrupt cause %u?\n", cause);
	}

	irq_exit_rcu();
	set_irq_regs(old);
}
