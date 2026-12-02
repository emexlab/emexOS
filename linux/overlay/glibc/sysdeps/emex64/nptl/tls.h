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

#ifndef _EMEX64_TLS_H
#define _EMEX64_TLS_H

#include <dl-sysdep.h>

#ifndef __ASSEMBLER__
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <dl-dtv.h>
#include "thread_pointer.h"

#define READ_THREAD_POINTER() (__thread_pointer())

#include <sysdep.h>

#define TLS_DTV_AT_TP   1
#define TLS_TCB_AT_TP   0

#include <nptl/descr.h>

typedef struct {
    dtv_t *dtv;
    void *private;
} tcbhead_t;

#define TLS_INIT_TCB_SIZE       0
#define TLS_INIT_TCB_ALIGN      __alignof__(struct pthread)

#define TLS_TCB_SIZE            0
#define TLS_TCB_ALIGN           __alignof__(struct pthread)

#define TLS_PRE_TCB_SIZE        (sizeof (struct pthread) + ((sizeof (tcbhead_t) + TLS_TCB_ALIGN - 1) & ~(TLS_TCB_ALIGN - 1)))

#define TLS_TCB_OFFSET	        0

#define INSTALL_DTV(tcbp, dtvp) (((tcbhead_t *) (tcbp))[-1].dtv = (dtvp) + 1)
#define INSTALL_NEW_DTV(dtv)    (THREAD_DTV() = (dtv))

#define GET_DTV(tcbp)           (((tcbhead_t *) (tcbp))[-1].dtv)

#define TLS_INIT_TP(tcbp)                                           \
        ({ __asm__ __volatile__ ("mov er15, %0"                     \
               : : "r" ((char *)(tcbp) + TLS_TCB_OFFSET)            \
               : "memory");                                         \
     true; })

#define THREAD_DTV()            (((tcbhead_t *) (READ_THREAD_POINTER() - TLS_TCB_OFFSET))[-1].dtv)

#define THREAD_SELF             ((struct pthread *) (READ_THREAD_POINTER() - TLS_TCB_OFFSET - TLS_PRE_TCB_SIZE))

#define TLS_DEFINE_INIT_TP(tp, pd) void *tp = (void *) (pd) + TLS_TCB_OFFSET + TLS_PRE_TCB_SIZE

#define DB_THREAD_SELF REGISTER(64, 64, 26 * 8, - TLS_TCB_OFFSET - TLS_PRE_TCB_SIZE)

#include <tcb-access.h>

#define NO_TLS_OFFSET               -1

#define THREAD_GSCOPE_IN_TCB        1
#define THREAD_GSCOPE_FLAG_UNUSED   0
#define THREAD_GSCOPE_FLAG_USED     1
#define THREAD_GSCOPE_FLAG_WAIT     2
#define THREAD_GSCOPE_RESET_FLAG()                                                                                                  \
    do                                                                                                                              \
    {                                                                                                                               \
        int __res = atomic_exchange_release(&THREAD_SELF->header.gscope_flag, THREAD_GSCOPE_FLAG_UNUSED);                           \
        if(__res == THREAD_GSCOPE_FLAG_WAIT)                                                                                        \
        {                                                                                                                           \
            lll_futex_wake(&THREAD_SELF->header.gscope_flag, 1, LLL_PRIVATE);                                                       \
        }                                                                                                                           \
    }                                                                                                                               \
    while(0)
#define THREAD_GSCOPE_SET_FLAG()                                                                                                    \
    do                                                                                                                              \
    {                                                                                                                               \
        THREAD_SELF->header.gscope_flag = THREAD_GSCOPE_FLAG_USED;                                                                  \
        atomic_write_barrier();                                                                                                     \
    }                                                                                                                               \
    while(0)

#endif /* __ASSEMBLER__ */

#endif /* _EMEX64_TLS_H */
