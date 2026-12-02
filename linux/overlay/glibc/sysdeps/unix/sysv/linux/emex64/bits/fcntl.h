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

#ifndef _FCNTL_H
#error "Never use <bits/fcntl.h> directly, include <fcntl.h> instead."
#endif /* _FCNTL_H */

#include <bits/wordsize.h>

#define __O_LARGEFILE 0

#define F_GETLK64 5
#define F_SETLK64 6
#define F_SETLKW64 7

struct flock {
    short int l_type;
    short int l_whence;
#ifndef __USE_FILE_OFFSET64
    __off_t l_start;
    __off_t l_len;
#else
    __off64_t l_start;
    __off64_t l_len;
#endif /* __USE_FILE_OFFSET64 */
    __pid_t l_pid;
};

#ifdef __USE_LARGEFILE64
struct flock64 {
    short int l_type;
    short int l_whence;
    __off64_t l_start;
    __off64_t l_len;
    __pid_t l_pid;
};
#endif /* __USE_LARGEFILE64*/

#include <bits/fcntl-linux.h>
