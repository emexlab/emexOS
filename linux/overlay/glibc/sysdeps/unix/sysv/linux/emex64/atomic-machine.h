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

#ifndef _LINUX_EMEX64_BITS_ATOMIC_H
#define _LINUX_EMEX64_BITS_ATOMIC_H

#define atomic_full_barrier() __sync_synchronize()

#define __HAVE_64B_ATOMICS 1
#define USE_ATOMIC_COMPILER_BUILTINS 1
#define ATOMIC_EXCHANGE_USES_CAS 0

#define __arch_compare_and_exchange_bool_8_int(mem, newval, oldval, model)                              \
    ({                                                                                                  \
        typeof(*mem) __oldval = (oldval);                                                               \
        !__atomic_compare_exchange_n(mem, (void *) &__oldval, newval, 0, model, __ATOMIC_RELAXED);      \
    })

#define __arch_compare_and_exchange_bool_16_int(mem, newval, oldval, model)                             \
    ({                                                                                                  \
        typeof(*mem) __oldval = (oldval);                                                               \
        !__atomic_compare_exchange_n(mem, (void *) &__oldval, newval, 0, model, __ATOMIC_RELAXED);      \
    })

#define __arch_compare_and_exchange_bool_32_int(mem, newval, oldval, model)                             \
    ({                                                                                                  \
        typeof(*mem) __oldval = (oldval);                                                               \
        !__atomic_compare_exchange_n(mem, (void *) &__oldval, newval, 0, model, __ATOMIC_RELAXED);      \
    })

#define __arch_compare_and_exchange_bool_64_int(mem, newval, oldval, model)                             \
    ({                                                                                                  \
        typeof(*mem) __oldval = (oldval);                                                               \
        !__atomic_compare_exchange_n(mem, (void *) &__oldval, newval, 0, model, __ATOMIC_RELAXED);      \
    })

#define __arch_compare_and_exchange_val_8_int(mem, newval, oldval, model)                               \
    ({                                                                                                  \
        typeof(*mem) __oldval = (oldval);                                                               \
        __atomic_compare_exchange_n(mem, (void *) &__oldval, newval, 0, model, __ATOMIC_RELAXED);       \
        __oldval;                                                                                       \
    })

#define __arch_compare_and_exchange_val_16_int(mem, newval, oldval, model)                              \
    ({                                                                                                  \
        typeof(*mem) __oldval = (oldval);                                                               \
        __atomic_compare_exchange_n(mem, (void *) &__oldval, newval, 0, model, __ATOMIC_RELAXED);       \
        __oldval;                                                                                       \
    })

#define __arch_compare_and_exchange_val_32_int(mem, newval, oldval, model)                              \
    ({                                                                                                  \
        typeof(*mem) __oldval = (oldval);                                                               \
        __atomic_compare_exchange_n(mem, (void *) &__oldval, newval, 0,  model, __ATOMIC_RELAXED);      \
        __oldval;                                                                                       \
    })

#define __arch_compare_and_exchange_val_64_int(mem, newval, oldval, model)                              \
    ({                                                                                                  \
        typeof(*mem) __oldval = (oldval);                                                               \
        __atomic_compare_exchange_n(mem, (void *) &__oldval, newval, 0, model, __ATOMIC_RELAXED);       \
        __oldval;                                                                                       \
    })

#define atomic_compare_and_exchange_bool_acq(mem, new, old)	__atomic_bool_bysize(__arch_compare_and_exchange_bool, int, mem, new, old, __ATOMIC_ACQUIRE)
#define atomic_compare_and_exchange_val_acq(mem, new, old) __atomic_val_bysize(__arch_compare_and_exchange_val, int, mem, new, old, __ATOMIC_ACQUIRE)
#define atomic_compare_and_exchange_val_rel(mem, new, old) __atomic_val_bysize(__arch_compare_and_exchange_val, int, mem, new, old, __ATOMIC_RELEASE)

#define __arch_exchange_8_int(mem, newval, model) __atomic_exchange_n(mem, newval, model)
#define __arch_exchange_16_int(mem, newval, model) __atomic_exchange_n(mem, newval, model)
#define __arch_exchange_32_int(mem, newval, model) __atomic_exchange_n(mem, newval, model)
#define __arch_exchange_64_int(mem, newval, model) __atomic_exchange_n(mem, newval, model)
#define atomic_exchange_acq(mem, value) __atomic_val_bysize(__arch_exchange, int, mem, value, __ATOMIC_ACQUIRE)
#define atomic_exchange_rel(mem, value) __atomic_val_bysize(__arch_exchange, int, mem, value, __ATOMIC_RELEASE)

#define __arch_exchange_and_add_8_int(mem, value, model) __atomic_fetch_add(mem, value, model)
#define __arch_exchange_and_add_16_int(mem, value, model) __atomic_fetch_add(mem, value, model)
#define __arch_exchange_and_add_32_int(mem, value, model) __atomic_fetch_add(mem, value, model)
#define __arch_exchange_and_add_64_int(mem, value, model) __atomic_fetch_add(mem, value, model)
#define atomic_exchange_and_add_acq(mem, value) __atomic_val_bysize(__arch_exchange_and_add, int, mem, value, __ATOMIC_ACQUIRE)
#define atomic_exchange_and_add_rel(mem, value) __atomic_val_bysize(__arch_exchange_and_add, int, mem, value, __ATOMIC_RELEASE)

#define catomic_exchange_and_add(mem, value) atomic_exchange_and_add(mem, value)

#endif /* _LINUX_EMEX64_BITS_ATOMIC_H */
