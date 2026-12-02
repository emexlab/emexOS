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
#include <stdbool.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/param.h>
#include <errno.h>
#include <pthread.h>
#include <dlfcn.h>
#include <link.h>
#include <libhook/libhook.h>
#include <libhook/bitbolt.h>
#include <libhook/alloc.h>
#include <libhook/table.h>

static int lh_page_prot(const void *addr)
{
    FILE *maps = fopen("/proc/self/maps", "r");
    if(!maps)
    {
        return -1;
    }

    uintptr_t at = (uintptr_t)addr, start, end;
    char perms[5], line[512];
    int prot = -1;

    while(fgets(line, sizeof(line), maps))
    {
        if(sscanf(line, "%lx-%lx %4s", &start, &end, perms) != 3)
        {
            continue;
        }
        if(at >= start && at < end)
        {
            prot = (perms[0] == 'r' ? PROT_READ  : 0) | (perms[1] == 'w' ? PROT_WRITE : 0) | (perms[2] == 'x' ? PROT_EXEC  : 0);
            break;
        }
    }
    fclose(maps);
    return prot;
}

typedef enum {
    JIT_INSN_OK,
    JIT_INSN_RELOC,
    JIT_INSN_REFUSE,
} jit_insn_kind;

typedef struct {
    ssize_t size;
    jit_insn_kind kind;
    size_t imm_off;
    uint8_t opcode;
    uint8_t argc;
    uint8_t coding[EMEX64_MAX_ARGS];
    uint64_t value[EMEX64_MAX_ARGS];
} jit_insn_t;

static int jit_branch_operand(uint8_t opcode)
{
    switch(opcode)
    {
        case kE64OpcodeB:
        case kE64OpcodeBL:
        case kE64OpcodeBLW:
        case kE64OpcodeBLA:
        case kE64OpcodeBE:
        case kE64OpcodeBNE:
        case kE64OpcodeBLT:
        case kE64OpcodeBGT:
        case kE64OpcodeBLE:
        case kE64OpcodeBGE:
            return 0;
        case kE64OpcodeBZ:
        case kE64OpcodeBNZ:
            return 1;
        case kE64OpcodeBBZ:
        case kE64OpcodeBBNZ:
        case kE64OpcodeCBLT:
        case kE64OpcodeCBEQ:
        case kE64OpcodeCBNE:
        case kE64OpcodeCBGE:
        case kE64OpcodeCBLTU:
        case kE64OpcodeCBGEU:
            return 2;
        default:
            return -1;
    }
}

static bool jit_is_call(uint8_t opcode)
{
    return opcode == kE64OpcodeBL || opcode == kE64OpcodeBLW || opcode == kE64OpcodeBLA;
}

static bool jit_branch_target(const jit_insn_t *insn,
                              uintptr_t address,
                              uintptr_t *target)
{
    int index = jit_branch_operand(insn->opcode);
    if(index < 0 || index >= insn->argc)
    {
        return false;
    }

    uint64_t value = insn->value[index];
    switch(insn->coding[index])
    {
        case kE64ParameterCodingImm4:
            *target = address + (uintptr_t)(int64_t)((int8_t)(uint8_t)(value << 4) >> 4);
            return true;
        case kE64ParameterCodingImm8:
            *target = address + (uintptr_t)(int64_t)(int8_t)value;
            return true;
        case kE64ParameterCodingImm16:
            *target = address + (uintptr_t)(int64_t)(int16_t)value;
            return true;
        case kE64ParameterCodingImm32:
            *target = address + (uintptr_t)(int64_t)(int32_t)value;
            return true;
        case kE64ParameterCodingImm64:
        case kE64ParameterCodingAddr64:
            *target = (uintptr_t)value;
            return true;
        default:
            return false;
    }
}

static jit_insn_t jit_decode(const uint64_t *instr_ptr)
{
    jit_insn_t out = { .size = -1, .kind = JIT_INSN_REFUSE };
    bitbolt_t bb = { (const uint8_t *)instr_ptr, 0, 0, 0 };

    E64Opcode opcode = (uint8_t)bb_read(&bb, 8);
    if(opcode > kE64OpcodeMAX)
    {
        errno = ENOEXEC;
        return out;
    }
    out.opcode = opcode;

    const emex64_opfunc_entry_t *entry = &kE64OpfuncTable[opcode];

    bool reads_pc = false;
    bool has_addr64 = false;
    size_t addr64_off = 0;

    /* the same way the CPU reads it */
    uint8_t maxarg = entry->maxargs;
    uint8_t i = 0;
    uint8_t offsetI = 0;
    bool offsetMode = false;
    for(; i < maxarg; i++)
    {
        E64ParameterCoding coding = (uint8_t)bb_read(&bb, 4);
        uint64_t value = 0;
        switch(coding)
        {
            case kE64ParameterCodingEnd:
                /* less operands than it can take */
                goto ended;
            case kE64ParameterCodingReg:
                value = bb_read(&bb, 4);
                if(value == kE64RegisterPC)
                {
                    reads_pc = true;
                }
                break;
            case kE64ParameterCodingRegExtended:
            case kE64ParameterCodingRegFloat:
            case kE64ParameterCodingRegImmInc:
            case kE64ParameterCodingRegImmDec:
                value = bb_read(&bb, 4);
                break;
            case kE64ParameterCodingAddr64:
                bb_align(&bb);
                addr64_off = (size_t)(bb.pos >> 3);
                has_addr64 = true;
                value = bb_read(&bb, kImmBits[coding]);
                break;
            case kE64ParameterCodingImm4:
            case kE64ParameterCodingImm8:
            case kE64ParameterCodingImm16:
            case kE64ParameterCodingImm32:
            case kE64ParameterCodingImm64:
                value = bb_read(&bb, kImmBits[coding]);
                break;
            case kE64ParameterCodingOffsetAdd:
            case kE64ParameterCodingOffsetSub:
                if(offsetMode)
                {
                    errno = ENOEXEC;
                    return out;
                }
                offsetMode = true;
                offsetI = 2;
                maxarg += 3;
                out.coding[i] = coding;
                continue;
            default:
                errno = ENOEXEC;
                return out;
        }

        if(offsetMode)
        {
            if(--offsetI == 0)
            {
                i -= 2;
                maxarg -= 3;
                offsetMode = false;
            }
        }
        else
        {
            out.coding[i] = coding;
            out.value[i] = value;
        }
    }

ended:
    if(offsetMode || i < entry->minargs)
    {
        errno = ENOEXEC;
        return out;
    }
    out.argc = i;
    out.size = (ssize_t)((bb.pos + 7u) >> 3);

    /* a branch with a distance in it goes somewhere else when it is moved */
    int target = jit_branch_operand(opcode);
    bool relative = false;
    if(target >= 0 && target < out.argc)
    {
        uint8_t coding = out.coding[target];
        relative = coding == kE64ParameterCodingImm4 || coding == kE64ParameterCodingImm8 || coding == kE64ParameterCodingImm16 || coding == kE64ParameterCodingImm32;
    }

    if(relative)
    {
        out.kind = JIT_INSN_REFUSE;
    }
    else if(reads_pc && has_addr64)
    {
        out.kind = JIT_INSN_RELOC;
        out.imm_off = addr64_off;
    }
    else if(reads_pc)
    {
        out.kind = JIT_INSN_REFUSE;
    }
    else
    {
        out.kind = JIT_INSN_OK;
    }
    return out;
}

#define LH_BRANCH_ADDR64    ((size_t)10)
#define LH_BRANCH_REL32     ((size_t)6)

static bool lh_rel32_reaches(void *target,
                             void *redirect)
{
    int64_t distance = (int64_t)((uintptr_t)redirect - (uintptr_t)target);
    return distance >= INT32_MIN && distance <= INT32_MAX;
}

/* costs 10 bytes */
static void lh_emit_branch_addr64(void *target,
                                  void *redirect)
{
    *((uint8_t*)target) = kE64OpcodeB;
    *((uint8_t*)((uintptr_t)target + 1)) = kE64ParameterCodingAddr64;
    *((uint64_t*)((uintptr_t)target + 2)) = (uint64_t)redirect;
}

/* costs 6 bytes */
static void lh_emit_branch_rel32(void *target,
                                 void *redirect)
{
    uint32_t distance = (uint32_t)(int32_t)((uintptr_t)redirect - (uintptr_t)target);
    uint64_t bits = (uint64_t)kE64OpcodeB | ((uint64_t)kE64ParameterCodingImm32 << 8) | ((uint64_t)distance << 12);
    for(size_t i = 0; i < LH_BRANCH_REL32; i++)
    {
        ((uint8_t*)target)[i] = (uint8_t)(bits >> (i * 8));
    }
}

static size_t lh_func_size(void *func)
{
    Dl_info info;
    const ElfW(Sym) *symbol = NULL;
    if(dladdr1(func, &info, (void **)&symbol, RTLD_DL_SYMENT) == 0 || symbol == NULL || info.dli_saddr != func)
    {
        return 0;
    }
    return (size_t)symbol->st_size;
}

typedef struct {
    size_t size;
    void *stub;
} lh_patch_t;

static bool lh_patch_plan(void *target_func,
                          void *replacement_func,
                          lh_patch_t *patch)
{
    size_t have = lh_func_size(target_func);
    patch->stub = NULL;

    /* not even the short branch fits */
    if(have != 0 && have < LH_BRANCH_REL32)
    {
        errno = ENOSPC;
        return false;
    }

    if(lh_rel32_reaches(target_func, replacement_func))
    {
        patch->size = LH_BRANCH_REL32;
        return true;
    }

    void *stub = lh_alloc_near(LH_BRANCH_ADDR64, target_func);
    if(stub != NULL && lh_rel32_reaches(target_func, stub))
    {
        lh_emit_branch_addr64(stub, replacement_func);
        patch->stub = stub;
        patch->size = LH_BRANCH_REL32;
        return true;
    }
    lh_free(stub);

    if(have == 0 || have >= LH_BRANCH_ADDR64)
    {
        patch->size = LH_BRANCH_ADDR64;
        return true;
    }

    errno = ENOSPC;
    return false;
}

static void lh_patch_write(void *target_func,
                           void *replacement_func,
                           const lh_patch_t *patch)
{
    if(patch->size == LH_BRANCH_ADDR64)
    {
        lh_emit_branch_addr64(target_func, replacement_func);
    }
    else
    {
        lh_emit_branch_rel32(target_func, patch->stub != NULL ? patch->stub : replacement_func);
    }
}

bool lh_hook(void **original_func,
             void *replacement_func)
{
    /* first always sanity checking */
    if(original_func == NULL || replacement_func == NULL)
    {
        errno = EINVAL;
        return false;
    }

    /* target symbol */
    void *target_func = *original_func;
    if(target_func == NULL)
    {
        errno = EINVAL;
        return false;
    }

    int prot = lh_page_prot(target_func);
    if(prot < 0)
    {
        errno = EFAULT;
        return false;
    }

    /* necessary for CoW fallback atleast */
    if((prot & (PROT_EXEC | PROT_READ)) != (PROT_EXEC | PROT_READ))
    {
        errno = EPERM;
        return false;
    }

    /* the branch that gets there, and how much of the function it takes */
    lh_patch_t patch;
    if(!lh_patch_plan(target_func, replacement_func, &patch))
    {
        return false;
    }
    size_t func_size = lh_func_size(target_func);

    /* ensuring writability */
    uintptr_t first = (uintptr_t)target_func & ~(EXEC_PAGESIZE - 1);
    uintptr_t last = ((uintptr_t)target_func + patch.size - 1) & ~(EXEC_PAGESIZE - 1);

    size_t length = last - first + EXEC_PAGESIZE;
    bool was_writable = prot & PROT_WRITE;
    bool hooked = false;
    void *xmem = NULL;
    if(!was_writable)
    {
        if(mprotect((void*)first, length, prot | PROT_WRITE) != 0)
        {
            int why = errno;
            lh_free(patch.stub);
            errno = why;
            return false;
        }
    }

    /* the instructions the branch goes over move out, whole ones */
    size_t copy_size = 0;
    while(copy_size < patch.size)
    {
        jit_insn_t insn = jit_decode((void *)((uintptr_t)target_func + copy_size));
        if(insn.size <= 0 || insn.kind == JIT_INSN_REFUSE)
        {
            errno = (insn.kind == JIT_INSN_REFUSE) ? ENOTSUP : ENOEXEC;
            goto fail;
        }
        copy_size += (size_t)insn.size;
    }

    /* the last of them must not reach into the function that comes next */
    if(func_size != 0 && copy_size > func_size)
    {
        errno = ENOSPC;
        goto fail;
    }

    /* the copied instructions and the branch back */
    xmem = lh_alloc(copy_size + LH_BRANCH_ADDR64);
    if(xmem == NULL)
    {
        goto fail;
    }

    /* creating trampoline hook */
    memcpy(xmem, target_func, copy_size);

    int64_t delta = (int64_t)((uintptr_t)target_func - (uintptr_t)xmem);
    for(size_t off = 0; off < copy_size; )
    {
        jit_insn_t insn = jit_decode((uint64_t *)((uint8_t *)xmem + off));
        if(insn.kind == JIT_INSN_RELOC)
        {
            uint64_t *disp = (uint64_t *)((uint8_t *)xmem + off + insn.imm_off);
            *disp += (uint64_t)delta;
        }
        off += (size_t)insn.size;
    }

    lh_emit_branch_addr64((uint8_t *)xmem + copy_size, (uint8_t *)target_func + copy_size);
    lh_patch_write(target_func, replacement_func, &patch);
    *original_func = xmem;
    hooked = true;

fail:
    /* the protection it had before, and errno says why when it was refused */
    if(!was_writable)
    {
        int why = errno;
        mprotect((void*)first, length, prot);
        errno = why;
    }

    if(!hooked)
    {
        int why = errno;
        lh_free(xmem);
        lh_free(patch.stub);
        errno = why;
    }

    return hooked;
}

extern bool lh_redirect(void *original_func,
                        void *replacement_func)
{
    /* first always sanity checking */
    if(original_func == NULL || replacement_func == NULL)
    {
        errno = EINVAL;
        return false;
    }

    /* target symbol */
    int prot = lh_page_prot(original_func);
    if(prot < 0)
    {
        errno = EFAULT;
        return false;
    }

    /* necessary for CoW fallback atleast */
    if((prot & (PROT_EXEC | PROT_READ)) != (PROT_EXEC | PROT_READ))
    {
        errno = EPERM;
        return false;
    }

    /* the branch that gets there, and how much of the function it takes */
    lh_patch_t patch;
    if(!lh_patch_plan(original_func, replacement_func, &patch))
    {
        return false;
    }

    /* ensuring writability */
    uintptr_t first = (uintptr_t)original_func & ~(EXEC_PAGESIZE - 1);
    uintptr_t last = ((uintptr_t)original_func + patch.size - 1) & ~(EXEC_PAGESIZE - 1);

    size_t length = last - first + EXEC_PAGESIZE;
    bool was_writable = prot & PROT_WRITE;
    bool redirected = false;
    if(!was_writable)
    {
        if(mprotect((void*)first, length, prot | PROT_WRITE) != 0)
        {
            int why = errno;
            lh_free(patch.stub);
            errno = why;
            return false;
        }
    }

    /* creating redirection */
    lh_patch_write(original_func, replacement_func, &patch);

    redirected = true;

    /* the protection it had before, and errno says why when it was refused */
    if(!was_writable)
    {
        int why = errno;
        mprotect((void*)first, length, prot);
        errno = why;
    }

    return redirected;
}
