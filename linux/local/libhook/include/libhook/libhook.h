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

#ifndef LIBHOOK_H
#define LIBHOOK_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

/* main tools */
extern bool lh_hook(void **original_func, void *replacement_func);
extern bool lh_redirect(void *original_func, void *replacement_func);

#endif /* LIBHOOK_H */
