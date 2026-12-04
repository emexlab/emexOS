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

#include <exception.h>
#include <icm.h>
#include <mm/kmalloc.h>
#include <eboot_api.h>
#include <arch/emex64/csr.h>
#include <stdarg.h>

static const char *exception_str = NULL;
static const char *exception_names[] = {
    "unknown",
    "bad access",
    "permission denied",
    "bad instruction",
    "bad arithmetic",
    "page fault",
    "ktrr violation",
    "svc",
    "pointer authentication",
    "breakpoint"
};

static const char *exception_str_for_code(uint64_t code)
{
    if(exception_str != NULL)
    {
        return exception_str;
    }
    if(code >= sizeof(exception_names) / sizeof(exception_names[0]))
    {
        return exception_names[0];
    }
    return exception_names[code];
}

static void exception_putreg(const char *name,
                             uint64_t value)
{
    printf("%s: 0x%lx (%lu)\n", name, value, value);
}


void fw_hang(void)
{
    printf("[hang] ur computer has likely hung it self, you shall resurrect it\n");
    for(;;)
    {
        __asm__ __volatile__("hlt" ::: "memory");
    }
}

void exception_handler(struct icm_frame *frame)
{
    uint64_t code = cr_read(EMEX64_CREG_EXEC);

    printf("\n-- panic --\nexception code: 0x%lx\n", code);
    printf("reason: %s\n\n", exception_str_for_code(code));

    /* register dump by reading the interrupt stack frame */
    printf("-- register dump --\n");
    exception_putreg("pc", frame->pc);
    exception_putreg("sp", frame->sp);
    exception_putreg("fp", frame->fp);
    exception_putreg("cf", frame->cf);
    exception_putreg("fpc", frame->fpc);
    exception_putreg("r0", frame->r0);
    exception_putreg("r1", frame->r1);
    exception_putreg("r2", frame->r2);
    exception_putreg("r3", frame->r3);
    exception_putreg("r4", frame->r4);
    exception_putreg("r5", frame->r5);
    exception_putreg("r6", frame->r6);
    exception_putreg("r7", frame->r7);
    exception_putreg("r8", frame->r8);
    exception_putreg("r9", frame->r9);
    exception_putreg("rr", frame->rr);

    icm_unregister_all();

    frame->pc = (uint64_t)fw_hang;
    cr_write(EMEX64_CREG_EXEC, 0);
}

void exception_handler_bootstrap(void)
{
    icm_register_handler(EMEX64_IC_IRQ_EXCEPTION, exception_handler);
}

void panic(const char *reason)
{
    exception_str = reason;
    __asm__ __volatile__("brk 0" ::: "memory");
    __builtin_unreachable();
}
