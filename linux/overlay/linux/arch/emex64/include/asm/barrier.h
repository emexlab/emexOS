/* SPDX-License-Identifier: GPL-2.0 */

#ifndef _ASM_EMEX64_BARRIER_H
#define _ASM_EMEX64_BARRIER_H

#define mb()        __atomic_thread_fence(__ATOMIC_SEQ_CST)
#define rmb()		mb()
#define wmb()		mb()

#include <asm-generic/barrier.h>

#endif /* _ASM_EMEX64_BARRIER_H */
