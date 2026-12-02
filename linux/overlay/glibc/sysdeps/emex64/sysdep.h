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

#include <sysdeps/generic/sysdep.h>

#ifdef __ASSEMBLER__

#define ASM_SIZE_DIRECTIVE(name) .size name, . - name

#define ENTRY(name)                                         \
    .globl C_SYMBOL_NAME(name)           ASM_LINE_SEP       \
    .type C_SYMBOL_NAME(name), %function ASM_LINE_SEP       \
    C_LABEL(name)                        ASM_LINE_SEP       \
    cfi_startproc                        ASM_LINE_SEP       \
    CALL_MCOUNT

#define ENTRY_ALIGN(name, alignment) ENTRY(name)

#undef END
#define END(name)                                           \
    cfi_endproc                         ASM_LINE_SEP        \
    ASM_SIZE_DIRECTIVE(name)

#define L(label) .L##label
#define CALL_MCOUNT

#endif /* __ASSEMBLER__ */
