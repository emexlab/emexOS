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

#include <arch/emex64/mmio.h>
#include <arch/emex64/csr.h>
#include <arch/emex64/mmu.h>
#include <arch/emex64/spinlock.h>
#include <mm/pmap.h>
#include <mm/pmm.h>
#include <eboot_api.h>
#include <stdbool.h>
#include <eboot_api.h>

#define EMEX64_PT_LEVELS        4
#define EMEX64_PT_ENTRIES       1024ULL
#define EMEX64_PT_INDEX_MASK    0x3FFULL
#define EMEX64_VA_MAX           (1ULL << 53)

struct pmap {
    uint64_t *root_table;
    uint16_t asid;
};

static spinlock_t pmap_lock = SPINLOCK_INIT;

static struct pmap kernel_pmap_store;
pmap_t kernel_pmap = &kernel_pmap_store;

static const uint8_t pmap_level_shifts[EMEX64_PT_LEVELS] = { 43, 33, 23, 13 };

#define PMAP_PTE_USAGE  (EMEX64_MMU_PT_DIRTY | EMEX64_MMU_PT_ACCESSED)

struct pv_entry
{
    struct pv_entry *next;
    pmap_t pmap;
    uint64_t vaddr;
};

static struct pv_entry **pv_heads;
static uint8_t *pv_usage;
static uint64_t pv_pages;
static struct pv_entry *pv_free_list;

static struct pv_entry *pv_alloc(void)
{
    if(pv_free_list == NULL)
    {
        struct pv_entry *page = (struct pv_entry *)pmm_alloc(EMEX64_PAGE_SIZE);
        if(page == NULL)
        {
            return NULL;
        }
        for(uint64_t i = 0; i < EMEX64_PAGE_SIZE / sizeof(struct pv_entry); i++)
        {
            page[i].next = pv_free_list;
            pv_free_list = &page[i];
        }
    }

    struct pv_entry *pv = pv_free_list;
    pv_free_list = pv->next;
    return pv;
}

static void pv_release(struct pv_entry *pv)
{
    pv->next = pv_free_list;
    pv_free_list = pv;
}

static int64_t pv_index(pmap_t pmap,
                        uint64_t pte)
{
    if(pv_heads == NULL || pmap == kernel_pmap || (pte & EMEX64_MMU_PT_MMIO) != 0)
    {
        return -1;
    }
    uint64_t idx = (pte & EMEX64_MMU_PTB_PFN_MASK) >> 8;
    return idx < pv_pages ? (int64_t)idx : -1;
}

static bool pv_remember(pmap_t pmap,
                        uint64_t vaddr,
                        uint64_t pte)
{
    int64_t idx = pv_index(pmap, pte);
    if(idx < 0)
    {
        return true;
    }

    struct pv_entry *pv = pv_alloc();
    if(pv == NULL)
    {
        return false;
    }
    pv->pmap = pmap;
    pv->vaddr = vaddr;
    pv->next = pv_heads[idx];
    pv_heads[idx] = pv;
    return true;
}

static void pv_forget(pmap_t pmap,
                      uint64_t vaddr,
                      uint64_t pte)
{
    int64_t idx = pv_index(pmap, pte);
    if(idx < 0)
    {
        return;
    }

    pv_usage[idx] |= (uint8_t)(pte & PMAP_PTE_USAGE);
    for(struct pv_entry **link = &pv_heads[idx]; *link != NULL; link = &(*link)->next)
    {
        if((*link)->pmap == pmap && (*link)->vaddr == vaddr)
        {
            struct pv_entry *pv = *link;
            *link = pv->next;
            pv_release(pv);
            return;
        }
    }
}

static inline void pmap_tlb_flush(pmap_t pmap,
                                  uint64_t vaddr)
{
    __asm__ __volatile__("tlbi %0, %1" : : "r"(vaddr), "r"((uint64_t)pmap->asid) : "memory");
}

static uint64_t *pmap_alloc_table(void)
{
    uint64_t *table = (uint64_t *)pmm_alloc(EMEX64_PAGE_SIZE);
    if(table != NULL)
    {
        memset(table, 0, EMEX64_PAGE_SIZE);
    }
    return table;
}

static inline uint64_t pmap_encode_pfn(uint64_t paddr)
{
    return ((paddr >> 13) << 8) & EMEX64_MMU_PTB_PFN_MASK;
}

static inline uint64_t pmap_decode_pfn(uint64_t entry)
{
    return ((entry & EMEX64_MMU_PTB_PFN_MASK) >> 8) << 13;
}

static inline uint64_t pmap_encode_flags(pmap_t pmap,
                                         uint32_t prot,
                                         uint32_t flags)
{
    uint64_t pte_flags = EMEX64_MMU_PT_PRESENT;

    if((prot & VM_PROT_READ) != 0)
    {
        pte_flags |= EMEX64_MMU_PT_READ;
    }
    if((prot & VM_PROT_WRITE) != 0)
    {
        pte_flags |= EMEX64_MMU_PT_WRITE;
    }
    if((prot & VM_PROT_EXECUTE) != 0)
    {
        pte_flags |= EMEX64_MMU_PT_EXEC;
    }
    if((flags & PMAP_MMIO) != 0)
    {
        pte_flags |= EMEX64_MMU_PT_MMIO;
    }
    if(pmap != kernel_pmap)
    {
        pte_flags |= EMEX64_MMU_PT_USER;
    }
    if((flags & PMAP_USER) != 0)
    {
        pte_flags |= EMEX64_MMU_PT_USER;
    }

    return pte_flags;
}

static uint64_t *pmap_walk(pmap_t pmap,
                           uint64_t vaddr,
                           bool create)
{
    uint64_t *table = pmap->root_table;

    for(int level = 0; level < EMEX64_PT_LEVELS - 1; level++)
    {
        uint64_t idx = (vaddr >> pmap_level_shifts[level]) & EMEX64_PT_INDEX_MASK;
        uint64_t entry = table[idx];

        if((entry & EMEX64_MMU_PT_PRESENT) == 0)
        {
            if(!create)
            {
                return NULL;
            }

            uint64_t *next_table = pmap_alloc_table();
            if(next_table == NULL)
            {
                return NULL;
            }

            entry = pmap_encode_pfn((uint64_t)next_table) | EMEX64_MMU_PT_PRESENT;
            table[idx] = entry;
        }

        table = (uint64_t *)pmap_decode_pfn(entry);
    }

    uint64_t leaf_idx = (vaddr >> pmap_level_shifts[3]) & EMEX64_PT_INDEX_MASK;
    return &table[leaf_idx];
}

static int pmap_enter_locked(pmap_t pmap,
                             uint64_t vaddr,
                             uint64_t paddr,
                             uint32_t prot,
                             uint32_t flags)
{
    if(pmap == NULL || pmap->root_table == NULL || vaddr >= EMEX64_VA_MAX)
    {
        return -1;
    }

    vaddr = EMEX64_PAGE_ROUND_DOWN(vaddr);
    paddr = EMEX64_PAGE_ROUND_DOWN(paddr);

    if((flags & PMAP_MMIO) != 0 && paddr >= EMEX64_MMIO_BASE)
    {
        paddr -= EMEX64_MMIO_BASE;
    }

    if(paddr >= EMEX64_VA_MAX)
    {
        return -1;
    }

    uint64_t *pte = pmap_walk(pmap, vaddr, true);
    if(pte == NULL)
    {
        return -1;
    }

    uint64_t old = *pte;
    uint64_t new = pmap_encode_pfn(paddr) | pmap_encode_flags(pmap, prot, flags);
    bool present = (old & EMEX64_MMU_PT_PRESENT) != 0;
    bool same_page = present && ((old ^ new) & (EMEX64_MMU_PTB_PFN_MASK | EMEX64_MMU_PT_MMIO)) == 0;

    if(same_page)
    {
        new |= old & PMAP_PTE_USAGE;
    }
    else
    {
        if(!pv_remember(pmap, vaddr, new))
        {
            return -1;
        }
        if(present)
        {
            pv_forget(pmap, vaddr, old);
        }
    }

    *pte = new;
    if(present)
    {
        pmap_tlb_flush(pmap, vaddr);
    }
    return 0;
}

static void pmap_remove_locked(pmap_t pmap,
                               uint64_t start,
                               uint64_t end)
{
    if(pmap == NULL || pmap->root_table == NULL || end <= start)
    {
        return;
    }

    start = EMEX64_PAGE_ROUND_DOWN(start);
    if(end > EMEX64_VA_MAX)
    {
        end = EMEX64_VA_MAX;
    }

    for(uint64_t addr = start; addr < end; addr += EMEX64_PAGE_SIZE)
    {
        uint64_t *pte = pmap_walk(pmap, addr, false);
        if(pte != NULL && (*pte & EMEX64_MMU_PT_PRESENT) != 0)
        {
            pv_forget(pmap, addr, *pte);
            *pte = 0;
            pmap_tlb_flush(pmap, addr);
        }
    }
}

static void pmap_protect_locked(pmap_t pmap,
                                uint64_t start,
                                uint64_t end,
                                uint32_t prot)
{
    if(pmap == NULL || pmap->root_table == NULL || end <= start)
    {
        return;
    }

    start = EMEX64_PAGE_ROUND_DOWN(start);
    if(end > EMEX64_VA_MAX)
    {
        end = EMEX64_VA_MAX;
    }

    for(uint64_t addr = start; addr < end; addr += EMEX64_PAGE_SIZE)
    {
        uint64_t *pte = pmap_walk(pmap, addr, false);
        if(pte != NULL && (*pte & EMEX64_MMU_PT_PRESENT) != 0)
        {
            if(prot == VM_PROT_NONE)
            {
                pv_forget(pmap, addr, *pte);
                *pte = 0;
                pmap_tlb_flush(pmap, addr);
                continue;
            }

            uint32_t flags = ((*pte & EMEX64_MMU_PT_MMIO) != 0) ? PMAP_MMIO : 0;
            uint64_t pfn_bits = *pte & EMEX64_MMU_PTB_PFN_MASK;
            *pte = pfn_bits | pmap_encode_flags(pmap, prot, flags) | (*pte & PMAP_PTE_USAGE);
            pmap_tlb_flush(pmap, addr);
        }
    }
}

static bool pmap_extract_locked(pmap_t pmap,
                                uint64_t vaddr,
                                uint64_t *paddr_out)
{
    if(pmap == NULL || pmap->root_table == NULL || paddr_out == NULL || vaddr >= EMEX64_VA_MAX)
    {
        return false;
    }

    uint64_t *pte = pmap_walk(pmap, vaddr, false);
    if(pte == NULL || (*pte & EMEX64_MMU_PT_PRESENT) == 0)
    {
        return false;
    }

    uint64_t phys_base = pmap_decode_pfn(*pte);
    if((*pte & EMEX64_MMU_PT_MMIO) != 0)
    {
        phys_base += EMEX64_MMIO_BASE;
    }

    *paddr_out = phys_base + (vaddr & EMEX64_PAGE_MASK);
    return true;
}

pmap_t pmap_create(uint16_t asid)
{
    pmap_t pmap = (pmap_t)pmm_alloc(sizeof(struct pmap));
    if(pmap == NULL)
    {
        return NULL;
    }

    pmap->root_table = pmap_alloc_table();
    if(pmap->root_table == NULL)
    {
        pmm_free(pmap);
        return NULL;
    }

    pmap->asid = asid;
    return pmap;
}

static void pmap_free_level(pmap_t pmap,
                            uint64_t *table,
                            int level,
                            uint64_t vbase)
{
    if(table == NULL)
    {
        return;
    }

    for(uint64_t i = 0; i < EMEX64_PT_ENTRIES; i++)
    {
        if((table[i] & EMEX64_MMU_PT_PRESENT) == 0)
        {
            continue;
        }

        uint64_t vaddr = vbase | (i << pmap_level_shifts[level]);
        if(level < EMEX64_PT_LEVELS - 1)
        {
            uint64_t *child = (uint64_t *)pmap_decode_pfn(table[i]);
            pmap_free_level(pmap, child, level + 1, vaddr);
        }
        else
        {
            pv_forget(pmap, vaddr, table[i]);
        }
    }

    pmm_free(table);
}

static void pmap_destroy_locked(pmap_t pmap)
{
    if(pmap == NULL || pmap == kernel_pmap)
    {
        return;
    }

    pmap_free_level(pmap, pmap->root_table, 0, 0);
    pmm_free(pmap);
}

void pmap_activate(pmap_t pmap)
{
    cr_write(EMEX64_CREG_PTB, (((uint64_t)pmap->asid) << EMEX64_MMU_ASID_SHIFT) | pmap_encode_pfn((uint64_t)pmap->root_table) | EMEX64_MMU_PT_PRESENT);
}

void pmap_bootstrap(void)
{
    printf("PMAP: 4-level translation, 8K pages, 53-bit VA\n");
    uint64_t phys_end = EMEX64_PAGE_ROUND_DOWN(mmio_read64(EMEX64_MC_REG_SIZE));

    pv_pages = phys_end >> 13;
    pv_heads = (struct pv_entry **)pmm_alloc(pv_pages * sizeof(*pv_heads));
    pv_usage = (uint8_t *)pmm_alloc(pv_pages);
    if(pv_heads == NULL || pv_usage == NULL)
    {
        if(pv_heads != NULL)
        {
            pmm_free(pv_heads);
        }
        if(pv_usage != NULL)
        {
            pmm_free(pv_usage);
        }
        pv_heads = NULL;
        pv_usage = NULL;
        pv_pages = 0;
    }
    else
    {
        memset(pv_heads, 0, pv_pages * sizeof(*pv_heads));
        memset(pv_usage, 0, pv_pages);
    }

    printf("PMAP: %d physical pages\n", pv_pages);

    kernel_pmap_store.root_table = pmap_alloc_table();
    kernel_pmap_store.asid = 0;

    printf("PMAP: kernel PTB 0x%llx\n", kernel_pmap_store.root_table);

    for(uint64_t addr = 0; addr < phys_end; addr += EMEX64_PAGE_SIZE)
    {
        pmap_enter_locked(kernel_pmap, addr, addr, VM_PROT_READ | VM_PROT_WRITE | VM_PROT_EXECUTE, PMAP_WIRED);
    }

    for(uint64_t addr = EMEX64_MMIO_BASE; addr < EMEX64_MMIO_END; addr += EMEX64_PAGE_SIZE)
    {
        pmap_enter_locked(kernel_pmap, addr, addr, VM_PROT_READ | VM_PROT_WRITE, PMAP_MMIO | PMAP_WIRED);
    }

    pmap_activate(kernel_pmap);
}

static int64_t pv_page(uint64_t pa)
{
    uint64_t idx = pa >> 13;
    return (pv_heads != NULL && idx < pv_pages) ? (int64_t)idx : -1;
}

static void pmap_page_protect_locked(uint64_t pa,
                                     uint32_t prot)
{
    int64_t idx = pv_page(pa);
    if(idx < 0 || (prot & VM_PROT_WRITE) != 0)
    {
        return;
    }

    if(prot == VM_PROT_NONE)
    {
        while(pv_heads[idx] != NULL)
        {
            struct pv_entry *pv = pv_heads[idx];
            uint64_t *pte = pmap_walk(pv->pmap, pv->vaddr, false);
            if(pte != NULL && (*pte & EMEX64_MMU_PT_PRESENT) != 0)
            {
                pv_usage[idx] |= (uint8_t)(*pte & PMAP_PTE_USAGE);
                *pte = 0;
                pmap_tlb_flush(pv->pmap, pv->vaddr);
            }
            pv_heads[idx] = pv->next;
            pv_release(pv);
        }
        return;
    }

    uint64_t drop = EMEX64_MMU_PT_WRITE;
    if((prot & VM_PROT_EXECUTE) == 0)
    {
        drop |= EMEX64_MMU_PT_EXEC;
    }
    for(struct pv_entry *pv = pv_heads[idx]; pv != NULL; pv = pv->next)
    {
        uint64_t *pte = pmap_walk(pv->pmap, pv->vaddr, false);
        if(pte != NULL && (*pte & drop) != 0)
        {
            *pte &= ~drop;
            pmap_tlb_flush(pv->pmap, pv->vaddr);
        }
    }
}

static bool pv_test(uint64_t pa,
                    uint64_t bit)
{
    int64_t idx = pv_page(pa);
    if(idx < 0)
    {
        return false;
    }
    if((pv_usage[idx] & bit) != 0)
    {
        return true;
    }
    for(struct pv_entry *pv = pv_heads[idx]; pv != NULL; pv = pv->next)
    {
        uint64_t *pte = pmap_walk(pv->pmap, pv->vaddr, false);
        if(pte != NULL && (*pte & bit) != 0)
        {
            return true;
        }
    }
    return false;
}

static void pv_clear(uint64_t pa,
                     uint64_t bit)
{
    int64_t idx = pv_page(pa);
    if(idx < 0)
    {
        return;
    }
    pv_usage[idx] &= (uint8_t)~bit;
    for(struct pv_entry *pv = pv_heads[idx]; pv != NULL; pv = pv->next)
    {
        uint64_t *pte = pmap_walk(pv->pmap, pv->vaddr, false);
        if(pte != NULL && (*pte & bit) != 0)
        {
            *pte &= ~bit;
            pmap_tlb_flush(pv->pmap, pv->vaddr);
        }
    }
}

int pmap_enter(pmap_t pmap,
               uint64_t vaddr,
               uint64_t paddr,
               uint32_t prot,
               uint32_t flags)
{
    irq_state_t s = spin_lock_irqsave(&pmap_lock);
    int ret = pmap_enter_locked(pmap, vaddr, paddr, prot, flags);
    spin_unlock_irqrestore(&pmap_lock, s);
    return ret;
}

void pmap_remove(pmap_t pmap,
                 uint64_t start,
                 uint64_t end)
{
    irq_state_t s = spin_lock_irqsave(&pmap_lock);
    pmap_remove_locked(pmap, start, end);
    spin_unlock_irqrestore(&pmap_lock, s);
}

void pmap_protect(pmap_t pmap,
                  uint64_t start,
                  uint64_t end,
                  uint32_t prot)
{
    irq_state_t s = spin_lock_irqsave(&pmap_lock);
    pmap_protect_locked(pmap, start, end, prot);
    spin_unlock_irqrestore(&pmap_lock, s);
}

bool pmap_extract(pmap_t pmap,
                  uint64_t vaddr,
                  uint64_t *paddr_out)
{
    irq_state_t s = spin_lock_irqsave(&pmap_lock);
    bool ret = pmap_extract_locked(pmap, vaddr, paddr_out);
    spin_unlock_irqrestore(&pmap_lock, s);
    return ret;
}

void pmap_destroy(pmap_t pmap)
{
    irq_state_t s = spin_lock_irqsave(&pmap_lock);
    pmap_destroy_locked(pmap);
    spin_unlock_irqrestore(&pmap_lock, s);
}

void pmap_page_protect(uint64_t pa,
                       uint32_t prot)
{
    irq_state_t s = spin_lock_irqsave(&pmap_lock);
    pmap_page_protect_locked(pa, prot);
    spin_unlock_irqrestore(&pmap_lock, s);
}

bool pmap_is_modified(uint64_t pa)
{
    irq_state_t s = spin_lock_irqsave(&pmap_lock);
    bool ret = pv_test(pa, EMEX64_MMU_PT_DIRTY);
    spin_unlock_irqrestore(&pmap_lock, s);
    return ret;
}

void pmap_clear_modify(uint64_t pa)
{
    irq_state_t s = spin_lock_irqsave(&pmap_lock);
    pv_clear(pa, EMEX64_MMU_PT_DIRTY);
    spin_unlock_irqrestore(&pmap_lock, s);
}

bool pmap_is_referenced(uint64_t pa)
{
    irq_state_t s = spin_lock_irqsave(&pmap_lock);
    bool ret = pv_test(pa, EMEX64_MMU_PT_ACCESSED);
    spin_unlock_irqrestore(&pmap_lock, s);
    return ret;
}

void pmap_clear_reference(uint64_t pa)
{
    irq_state_t s = spin_lock_irqsave(&pmap_lock);
    pv_clear(pa, EMEX64_MMU_PT_ACCESSED);
    spin_unlock_irqrestore(&pmap_lock, s);
}
