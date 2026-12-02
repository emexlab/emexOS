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

#ifndef _EMEX64_LDSODEFS_H
#define _EMEX64_LDSODEFS_H 1

#include <elf.h>

struct La_emex64_regs;
struct La_emex64_retval;

#define ARCH_PLTENTER_MEMBERS						\
  ElfW(Addr) (*emex64_gnu_pltenter) (ElfW(Sym) *, unsigned int,	\
				     uintptr_t *, uintptr_t *,		\
				     struct La_emex64_regs *,		\
				     unsigned int *, const char *name,	\
				     long int *framesizep);

#define ARCH_PLTEXIT_MEMBERS						\
  unsigned int (*emex64_gnu_pltexit) (ElfW(Sym) *, unsigned int,	\
				      uintptr_t *, uintptr_t *,		\
				      const struct La_emex64_regs *,	\
				      struct La_emex64_retval *,	\
				      const char *);

#include_next <ldsodefs.h>

#endif
