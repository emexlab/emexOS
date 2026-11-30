/*
 * SPDX-License-Identifier: LicenseRef-EPSL-1.2
 *
 * Copyright (C) 2026 emexlab
 *
 * This file is part of emexOS.
 *
 * Licensed under the emexLabs Public Source License, version 1.2
 * (EPSL 1.2).
 *
 * Private use and modification are permitted under the license.
 * Redistribution of source or binaries, modified or unmodified,
 * requires prior written permission from emexLabs.
 *
 * External deployment is subject to the source-availability
 * requirements and other conditions of the license.
 *
 * Provided "AS IS", without warranty, to the extent permitted by law.
 *
 * See LICENSE for the full license terms.
 */

#ifndef __ARCH_EMEX64_SPINLOCK_H
#define __ARCH_EMEX64_SPINLOCK_H

#include <stdint.h>
#include <stdbool.h>
#include <arch/emex64/csr.h>

static inline void cpu_relax(void)
{
    __asm__ __volatile__("pause" : : : "memory");
}

static inline void compiler_barrier(void)
{
    __asm__ __volatile__("" : : : "memory");
}

typedef uint64_t irq_state_t;

static inline irq_state_t irq_save(void)
{
    uint64_t st = cr_read(EMEX64_CREG_STAT);
    if((st & EMEX64_CRSTAT_IE) != 0)
    {
        cr_write(EMEX64_CREG_STAT, st & ~(uint64_t)EMEX64_CRSTAT_IE);
    }
    compiler_barrier();
    return st & EMEX64_CRSTAT_IE;
}

static inline void irq_restore(irq_state_t state)
{
    compiler_barrier();
    if(state != 0)
    {
        cr_write(EMEX64_CREG_STAT, cr_read(EMEX64_CREG_STAT) | EMEX64_CRSTAT_IE);
    }
}

static inline bool irq_enabled(void)
{
    return (cr_read(EMEX64_CREG_STAT) & EMEX64_CRSTAT_IE) != 0;
}

typedef struct {
    volatile uint64_t locked;
} spinlock_t;

#define SPINLOCK_INIT   { 0 }

static inline void spin_init(spinlock_t *lock)
{
    __atomic_store_n(&lock->locked, 0, __ATOMIC_RELAXED);
}

static inline bool spin_trylock(spinlock_t *lock)
{
    return __atomic_exchange_n(&lock->locked, 1, __ATOMIC_ACQUIRE) == 0;
}

static inline void spin_lock(spinlock_t *lock)
{
    while(!spin_trylock(lock))
    {
        while(__atomic_load_n(&lock->locked, __ATOMIC_RELAXED) != 0)
        {
            cpu_relax();
        }
    }
}

static inline void spin_unlock(spinlock_t *lock)
{
    __atomic_store_n(&lock->locked, 0, __ATOMIC_RELEASE);
}

static inline bool spin_is_locked(spinlock_t *lock)
{
    return __atomic_load_n(&lock->locked, __ATOMIC_RELAXED) != 0;
}

static inline irq_state_t spin_lock_irqsave(spinlock_t *lock)
{
    irq_state_t state = irq_save();
    spin_lock(lock);
    return state;
}

static inline void spin_unlock_irqrestore(spinlock_t *lock,
                                          irq_state_t state)
{
    spin_unlock(lock);
    irq_restore(state);
}

#endif /* __ARCH_EMEX64_SPINLOCK_H */
