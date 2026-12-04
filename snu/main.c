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

#include <time.h>
#include <icm.h>
#include <exception.h>
#include <mm/pmm.h>
#include <mm/pmap.h>
#include <mm/kmalloc.h>
#include <eboot_api.h>
#include <arch/emex64/csr.h>
#include <arch/emex64/mmio.h>
#include <EmexToolchain/Boot/e64boot.h>

extern char __bss_start[] __attribute__((visibility("hidden")));
extern char __bss_end[] __attribute__((visibility("hidden")));

void kernel_main(struct e64_boot_info *info)
{
    /* entering kernel mode (SPTM comes later) */
    cr_write(EMEX64_CREG_EL, 1);

    memset(__bss_start, 0, ((size_t)__bss_end - (size_t)__bss_start));

    /* a kernel header as if it was xnu */
    static const char *const wday_names[7] = {
        "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"
    };
    static const char *const month_names[12] = {
        "Jan", "Feb", "Mar", "Apr", "May", "Jun",
        "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"
    };

    time_current_t time;
    time_current_get(&time);

    const char *wday = wday_names[time.weekday % 7];
    const char *mon = (time.month >= 1 && time.month <= 12) ? month_names[time.month - 1] : "???";

    printf("Shira Kernel Version 1.0.0: %s %s %02llu %02llu:%02llu:%02llu UTC %04llu; root:shira-1.0.0/RELEASE_EMEX64\n", wday, mon, (unsigned long long)time.day, (unsigned long long)time.hours, (unsigned long long)time.minutes, (unsigned long long)time.seconds, (unsigned long long)time.year);

    /* initializing all sub systems */
    icm_bootstrap();
    exception_handler_bootstrap();
    pmm_bootstrap();
    if(info->fb_base != 0 && info->fb_stride != 0 && info->fb_height != 0)
    {
        /* prevents the screen from flickering (yk since the fb could be allocated it self) */
        uint64_t fb_size = (uint64_t)info->fb_stride * (uint64_t)info->fb_height;
        pmm_reserve_range(info->fb_base, fb_size);
    }
    kmalloc_bootstrap();
    pmap_bootstrap();

    /* trying to create a new pmap for userspace PoC */
    pmap_t user_pmap = pmap_create(1);
    if(user_pmap == NULL)
    {
        printf("UTEST: pmap_create failed");
        goto fail;
    }
    printf("UTEST: PMAP = %p\n", user_pmap);

    uint64_t code_page = (uint64_t)&&el0_test & ~(uint64_t)(EMEX64_PAGE_SIZE - 1);
    if(pmap_enter(user_pmap, code_page, code_page, VM_PROT_READ | VM_PROT_EXECUTE, PMAP_USER) != 0)
    {
        printf("UTEST: failed to map user code\n");
        goto fail;
    }
    printf("UTEST: mapped page frame at %p as readable and executable (code)\n", (void *)code_page);

    uint64_t ustack = (uint64_t)pmm_alloc(EMEX64_PAGE_SIZE);
    uint64_t kstack = (uint64_t)__builtin_frame_address(0) & ~(uint64_t)(EMEX64_PAGE_SIZE - 1);
    if(pmap_enter(user_pmap, kstack, ustack, VM_PROT_READ | VM_PROT_WRITE, PMAP_USER) != 0)
    {
        printf("UTEST: failed to map user stack");
        goto fail;
    }
    printf("UTEST: mapped page frame %p at %p as readable and writable (stack)\n", (void *)ustack, (void *)kstack);

    panic("meow");
    goto fail;

    printf("UTEST: entering user pmap\n");
    pmap_activate(user_pmap);

    printf("UTEST: entering EL0\n");
    cr_write(EMEX64_CREG_EL, 0);

    /* userspace test lol */
el0_test:
    {
        for(;;)
        {
            __asm__ __volatile__("hlt");
        }
    }

fail:
    for(;;)
    {
        __asm__ __volatile__("hlt");
    }
}

__attribute__((naked, section(".text.entry")))
void _start(void)
{
    __asm__ __volatile__(
        "add r1, pc, __stack_top@pcrel\n\t"
        "mov sp, r1\n\t"
        "bl kernel_main@plt");
}
