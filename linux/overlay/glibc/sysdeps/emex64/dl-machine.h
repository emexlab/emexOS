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

#ifndef dl_machine_h
#define dl_machine_h

#define ELF_MACHINE_NAME "emex64"

#include <entry.h>
#include <elf/elf.h>
#include <sys/param.h>
#include <sysdep.h>
#include <dl-tls.h>
#include <dl-static-tls.h>
#include <dl-machine-rel.h>

#define ELF_MACHINE_JMP_SLOT    R_EMEX64_JUMP_SLOT

#define elf_machine_type_class(type)                            \
    ((ELF_RTYPE_CLASS_PLT * ((type) == ELF_MACHINE_JMP_SLOT))   \
        | (ELF_RTYPE_CLASS_COPY * ((type) == R_EMEX64_COPY)))

#define ELF_MACHINE_NO_REL      1
#define ELF_MACHINE_NO_RELA     0

#define DL_PLATFORM_INIT        dl_platform_init()

static inline void __attribute__((unused)) dl_platform_init(void)
{
    if(GLRO(dl_platform) != NULL && *GLRO(dl_platform) == '\0')
    {
        GLRO(dl_platform) = NULL;
    }
}

static inline int elf_machine_matches_host(const ElfW(Ehdr) *ehdr)
{
    return ehdr->e_machine == EM_EMEX64;
}

static inline ElfW(Addr) elf_machine_load_address(void)
{
    extern const ElfW(Ehdr) __ehdr_start attribute_hidden;
    return(ElfW(Addr)) &__ehdr_start;
}

static inline ElfW(Addr) elf_machine_dynamic(void)
{
    extern ElfW(Dyn) _DYNAMIC[] attribute_hidden;
    return (ElfW(Addr)) _DYNAMIC - elf_machine_load_address();
}

#define RTLD_START asm(                                             \
    ".text\n"                                                       \
    ".globl " __STRING(_start) "\n"                                 \
    ".type " __STRING(_start) ", %function\n"                       \
    __STRING(_start) ":\n"                                          \
    ".cfi_startproc\n"                                              \
    ".cfi_undefined pc\n"                                           \
    "mov r6, sp\n"                                                  \
    "mov r0, sp\n"                                                  \
    "sub sp, sp, 16\n"                                              \
    "and sp, sp, -16\n"                                             \
    "mov fp, 0\n"                                                   \
    "bl _dl_start@pcrel\n"                                          \
    "mov r7, rr\n"                                                  \
    "add r0, pc, _rtld_local@pcrel\n"                               \
    "ldq r0, [r0]\n"                                                \
    "ldq r1, [r6]\n"                                                \
    "add r2, r6, 8\n"                                               \
    "shl r3, r1, 3\n"                                               \
    "add r3, r3, r2\n"                                              \
    "add r3, r3, 8\n"                                               \
    "bl _dl_init@pcrel\n"                                           \
    "add r0, pc, _dl_fini@pcrel\n"                                  \
    "mov sp, r6\n"                                                  \
    "mov fp, 0\n"                                                   \
    "b r7\n"                                                        \
    ".cfi_endproc\n"                                                \
    ".size " __STRING(_start) ", . - " __STRING(_start) "\n"        \
    ".previous\n");

#define ARCH_LA_PLTENTER emex64_gnu_pltenter
#define ARCH_LA_PLTEXIT emex64_gnu_pltexit

#define elf_machine_plt_value(map, reloc, value) (value)

static inline ElfW(Addr) elf_machine_fixup_plt(struct link_map *map,
                                               lookup_t t,
                                               const ElfW(Sym) *refsym,
                                               const ElfW(Sym) *sym,
                                               const ElfW(Rela) *reloc,
                                               ElfW(Addr) *reloc_addr,
                                               ElfW(Addr) value)
{
    return *reloc_addr = value;
}

#endif /* !dl_machine_h */

#ifdef RESOLVE_MAP

static inline void __attribute__ ((always_inline)) elf_machine_rela(struct link_map *map,
                                                                    struct r_scope_elem *scope[],
                                                                    const ElfW(Rela) *reloc,
                                                                    const ElfW(Sym) *sym,
                                                                    const struct r_found_version *version,
                                                                    void *const reloc_addr,
                                                                    int skip_ifunc)
{
    ElfW(Addr) r_info = reloc->r_info;
    const unsigned long int r_type = ELFW(R_TYPE)(r_info);
    ElfW(Addr) *addr_field = (ElfW(Addr) *) reloc_addr;
    const ElfW(Sym) *const __attribute__ ((unused)) refsym = sym;
    struct link_map *sym_map = RESOLVE_MAP(map, scope, &sym, version, r_type);
    ElfW(Addr) value = 0;
    if(sym_map != NULL)
    {
        value = SYMBOL_ADDRESS (sym_map, sym, true) + reloc->r_addend;
    }

    if(sym != NULL && __glibc_unlikely(ELFW(ST_TYPE) (sym->st_info) == STT_GNU_IFUNC)
                   && __glibc_likely(sym->st_shndx != SHN_UNDEF)
                   && __glibc_likely(!skip_ifunc))
    {
        value = ((ElfW(Addr) (*) (int)) value) (GLRO(dl_hwcap));
    }

    switch(r_type)
    {
        case R_EMEX64_JUMP_SLOT:
        case R_EMEX64_GLOB_DAT:
        case R_EMEX64_ABS64:
            *addr_field = value;
            break;
        case R_EMEX64_NONE:
            break;
#ifndef RTLD_BOOTSTRAP
        case R_EMEX64_DTPMOD64:
            if(sym_map != NULL)
            {
                *addr_field = sym_map->l_tls_modid;
            }
            break;
        case R_EMEX64_DTPOFF64:
            if(sym != NULL)
            {
                *addr_field = TLS_DTPREL_VALUE(sym) + reloc->r_addend;
            }
            break;
        case R_EMEX64_TPOFF64:
            if(sym != NULL)
            {
                CHECK_STATIC_TLS(map, sym_map);
                *addr_field = TLS_TPREL_VALUE(sym_map, sym) + reloc->r_addend;
            }
            break;
        case R_EMEX64_COPY:
        {
            if(sym == NULL)
            {
                break;
            }
            if(__glibc_unlikely (sym->st_size > refsym->st_size) || (__glibc_unlikely(sym->st_size < refsym->st_size) && GLRO(dl_verbose)))
            {
                const char *strtab = (const char *)D_PTR(map, l_info[DT_STRTAB]);
                _dl_error_printf("%s: Symbol `%s' has different size in shared object, consider re-linking\n", rtld_progname ?: "<program name unknown>", strtab + refsym->st_name);
            }
            memcpy(reloc_addr, (void *)value,
            MIN(sym->st_size, refsym->st_size));
            break;
        }
        case R_EMEX64_RELATIVE:
            *addr_field = map->l_addr + reloc->r_addend;
            break;
#endif /* RTLD_BOOTSTRAP */
        default:
            _dl_reloc_bad_type(map, r_type, 0);
            break;
    }
}

static inline void __attribute__ ((always_inline)) elf_machine_rela_relative(ElfW(Addr) l_addr,
                                                                             const ElfW(Rela) *reloc,
                                                                             void *const reloc_addr)
{
    *(ElfW(Addr) *) reloc_addr = l_addr + reloc->r_addend;
}

static inline void __attribute__ ((always_inline)) elf_machine_lazy_rel(struct link_map *map,
                                                                        struct r_scope_elem *scope[],
                                                                        ElfW(Addr) l_addr,
                                                                        const ElfW(Rela) *reloc,
                                                                        int skip_ifunc)
{
    const unsigned int r_type = ELFW(R_TYPE)(reloc->r_info);
    _dl_reloc_bad_type (map, r_type, 1);
}

static inline int __attribute__ ((always_inline)) elf_machine_runtime_setup(struct link_map *l,
                                                                            struct r_scope_elem *scope[],
                                                                            int lazy,
                                                                            int profile)
{
    return 0;
}

#endif /* RESOLVE_MAP */
