/*
 * SPDX-License-Identifier: AGPL-3.0-or-later
 *
 * Copyright (C) 2026 emexlab
 *
 * This file is part of libhook.
 *
 * libhook is free software: you can redistribute it and/or modify
 * it under the terms of the GNU Affero General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * libhook is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public License
 * along with libhook. If not, see <https://www.gnu.org/licenses/>.
 */

#define _GNU_SOURCE
#include <stdio.h>
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/param.h>
#include <errno.h>
#include <pthread.h>
#include <dlfcn.h>
#include <link.h>
#include <libhook/alloc.h>

#define LH_RWX_ARENA_SIZE   ((size_t)EXEC_PAGESIZE * 8)
#define LH_RWX_ALIGN        ((size_t)16)

typedef struct lh_rwx_block {
    size_t size;
    size_t used;
} lh_rwx_block_t;

typedef struct lh_rwx_arena {
    struct lh_rwx_arena *next;
    size_t size;
} lh_rwx_arena_t;

static lh_rwx_arena_t *lh_rwx_arenas = NULL;
static pthread_mutex_t lh_rwx_lock = PTHREAD_MUTEX_INITIALIZER;

static inline lh_rwx_block_t *lh_rwx_first(lh_rwx_arena_t *arena)
{
    return (lh_rwx_block_t*)(arena + 1);
}

static inline lh_rwx_block_t *lh_rwx_next(lh_rwx_block_t *block)
{
    return (lh_rwx_block_t*)((uintptr_t)(block + 1) + block->size);
}

static inline uintptr_t lh_rwx_end(lh_rwx_arena_t *arena)
{
    return (uintptr_t)arena + arena->size;
}

#ifndef MAP_FIXED_NOREPLACE
#define MAP_FIXED_NOREPLACE 0x100000
#endif /* MAP_FIXED_NOREPLACE */

#define LH_RWX_NEAR_REACH   ((uintptr_t)0x7f000000)
#define LH_RWX_NEAR_STEP    ((uintptr_t)0x100000)

static inline bool lh_rwx_reaches(uintptr_t near,
                                  uintptr_t start,
                                  size_t length)
{
    if(near == 0)
    {
        return true;
    }
    uintptr_t lowest = near > LH_RWX_NEAR_REACH ? near - LH_RWX_NEAR_REACH : 0;
    uintptr_t highest = near < UINTPTR_MAX - LH_RWX_NEAR_REACH ? near + LH_RWX_NEAR_REACH : UINTPTR_MAX;
    return start >= lowest && start + length <= highest && start + length >= start;
}

static void *lh_rwx_map_near(size_t length,
                             uintptr_t near)
{
    uintptr_t base = near & ~((uintptr_t)EXEC_PAGESIZE - 1);
    for(uintptr_t distance = LH_RWX_NEAR_STEP; distance < LH_RWX_NEAR_REACH; distance += LH_RWX_NEAR_STEP)
    {
        for(int side = 0; side < 2; side++)
        {
            uintptr_t at;
            if(side == 0)
            {
                if(base <= distance)
                {
                    continue;
                }
                at = base - distance;
            }
            else
            {
                if(base > UINTPTR_MAX - distance - length)
                {
                    continue;
                }
                at = base + distance;
            }
            if(!lh_rwx_reaches(near, at, length))
            {
                continue;
            }

            void *mem = mmap((void*)at, length, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
            if(mem == MAP_FAILED)
            {
                continue;
            }

            if(lh_rwx_reaches(near, (uintptr_t)mem, length))
            {
                return mem;
            }
            munmap(mem, length);
        }
    }

    errno = ENOMEM;
    return MAP_FAILED;
}

static lh_rwx_arena_t *lh_rwx_arena_new(size_t size,
                                        uintptr_t near)
{
    /* room for the two headers, in whole pages, never less than the usual arena */
    size_t length = size + sizeof(lh_rwx_arena_t) + sizeof(lh_rwx_block_t);
    length = (length + EXEC_PAGESIZE - 1) & ~((size_t)EXEC_PAGESIZE - 1);
    if(length < LH_RWX_ARENA_SIZE)
    {
        length = LH_RWX_ARENA_SIZE;
    }

    lh_rwx_arena_t *arena;
    if(near != 0)
    {
        arena = lh_rwx_map_near(length, near);
    }
    else
    {
        arena = mmap(NULL, length, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    }
    if(arena == MAP_FAILED)
    {
        return NULL;
    }

    /* one free block over all of it */
    arena->size = length;
    lh_rwx_block_t *block = lh_rwx_first(arena);
    block->size = length - sizeof(lh_rwx_arena_t) - sizeof(lh_rwx_block_t);
    block->used = 0;

    arena->next = lh_rwx_arenas;
    lh_rwx_arenas = arena;
    return arena;
}

static void *lh_rwx_take(lh_rwx_block_t *block,
                         size_t size)
{
    size_t rest = block->size - size;
    if(rest >= sizeof(lh_rwx_block_t) + LH_RWX_ALIGN)
    {
        block->size = size;
        lh_rwx_block_t *split = lh_rwx_next(block);
        split->size = rest - sizeof(lh_rwx_block_t);
        split->used = 0;
    }
    block->used = 1;
    return block + 1;
}

static void *lh_alloc_reach(size_t size,
                            uintptr_t near)
{
    /* no memory needed huh */
    if(size == 0)
    {
        errno = EINVAL;
        return NULL;
    }
    if(size > SIZE_MAX / 2)
    {
        errno = ENOMEM;
        return NULL;
    }
    size = (size + LH_RWX_ALIGN - 1) & ~(LH_RWX_ALIGN - 1);

    void *mem_ptr = NULL;

    /* entering critical phase */
    pthread_mutex_lock(&lh_rwx_lock);

    /* the first free block that is big enough */
    for(lh_rwx_arena_t *arena = lh_rwx_arenas; arena != NULL && mem_ptr == NULL; arena = arena->next)
    {
        if(!lh_rwx_reaches(near, (uintptr_t)arena, arena->size))
        {
            continue;
        }
        for(lh_rwx_block_t *block = lh_rwx_first(arena); (uintptr_t)block < lh_rwx_end(arena); block = lh_rwx_next(block))
        {
            if(!block->used && block->size >= size)
            {
                mem_ptr = lh_rwx_take(block, size);
                break;
            }
        }
    }

    /* a new arena */
    if(mem_ptr == NULL)
    {
        lh_rwx_arena_t *arena = lh_rwx_arena_new(size, near);
        if(arena != NULL)
        {
            mem_ptr = lh_rwx_take(lh_rwx_first(arena), size);
        }
    }

    pthread_mutex_unlock(&lh_rwx_lock);
    return mem_ptr;
}

void *lh_alloc(size_t size)
{
    return lh_alloc_reach(size, 0);
}

void *lh_alloc_near(size_t size,
                    void *near)
{
    if(near == NULL)
    {
        errno = EINVAL;
        return NULL;
    }
    return lh_alloc_reach(size, (uintptr_t)near);
}

void lh_free(void *ptr)
{
    if(ptr == NULL)
    {
        return;
    }

    pthread_mutex_lock(&lh_rwx_lock);

    /* the arena it is in */
    lh_rwx_arena_t **link = &lh_rwx_arenas;
    lh_rwx_arena_t *arena = lh_rwx_arenas;
    while(arena != NULL && !((uintptr_t)ptr > (uintptr_t)arena && (uintptr_t)ptr < lh_rwx_end(arena)))
    {
        link = &arena->next;
        arena = arena->next;
    }

    /* its block: a pointer that is not from lh_alloc_rwx or was freed already is left alone */
    lh_rwx_block_t *found = NULL;
    if(arena != NULL)
    {
        for(lh_rwx_block_t *block = lh_rwx_first(arena); (uintptr_t)block < lh_rwx_end(arena); block = lh_rwx_next(block))
        {
            if((void*)(block + 1) == ptr)
            {
                found = block;
                break;
            }
        }
    }

    if(found == NULL || !found->used)
    {
        pthread_mutex_unlock(&lh_rwx_lock);
        return;
    }
    found->used = 0;

    /* free blocks next to each other become one */
    lh_rwx_block_t *block = lh_rwx_first(arena);
    while((uintptr_t)lh_rwx_next(block) < lh_rwx_end(arena))
    {
        lh_rwx_block_t *next = lh_rwx_next(block);
        if(!block->used && !next->used)
        {
            block->size += sizeof(lh_rwx_block_t) + next->size;
        }
        else
        {
            block = next;
        }
    }

    block = lh_rwx_first(arena);
    if(!block->used && (uintptr_t)lh_rwx_next(block) == lh_rwx_end(arena) && (arena->next != NULL || link != &lh_rwx_arenas))
    {
        *link = arena->next;
        munmap(arena, arena->size);
    }

    pthread_mutex_unlock(&lh_rwx_lock);
}
