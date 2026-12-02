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

#define JB_R6   0   /* r6-r9 */
#define JB_ER8  4   /* er8-er14 */
#define JB_FR8  11  /* fr8-fr15 */
#define JB_SP   19
#define JB_FP   20
#define JB_PC   21

#define JB_FRAME_ADDRESS(buf) ((void *) (buf)[JB_SP])
