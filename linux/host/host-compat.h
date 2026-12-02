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

#ifndef EMEX64_HOST_COMPAT_H
#define EMEX64_HOST_COMPAT_H

#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <sys/types.h>
#include <unistd.h>

#define uuid_t emex64_kernel_uuid_t

#ifndef O_LARGEFILE
#define O_LARGEFILE 0
#endif /* O_LARGEFILE */

static inline ssize_t emex64_copy_file_range(int in, void *in_off, int out, void *out_off, size_t len, unsigned int flags)
{
	errno = ENOSYS;
	return -1;
}

static inline char *emex64_strchrnul(const char *s, int c)
{
	while(*s && *s != (char)c)
	{
		s++;
	}
	return (char *)s;
}

#define copy_file_range emex64_copy_file_range
#define strchrnul emex64_strchrnul

#endif /* EMEX64_HOST_COMPAT_H */
