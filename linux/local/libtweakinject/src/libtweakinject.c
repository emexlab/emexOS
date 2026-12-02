/*
 * SPDX-License-Identifier: AGPL-3.0-or-later
 *
 * Copyright (C) 2026 emexlab
 *
 * This file is part of libtweakinject.
 *
 * libtweakinject is free software: you can redistribute it and/or modify
 * it under the terms of the GNU Affero General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * libtweakinject is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public License
 * along with libtweakinject. If not, see <https://www.gnu.org/licenses/>.
 */

#define _GNU_SOURCE
#include <dirent.h>
#include <dlfcn.h>
#include <limits.h>
#include <link.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/auxv.h>
#include <sys/stat.h>
#include <unistd.h>
#include <ctype.h>
#include <fcntl.h>
#include <plist/plist.h>

#define TWEAK_DIR     "/usr/lib/tweakinject"
#define TWEAK_DISABLE "/etc/tweakinject/disabled"

static char self_exe[PATH_MAX];

static int library_callback(struct dl_phdr_info *info,
                            size_t size,
                            void *data)
{
    const char *name = info->dlpi_name;
    if(name == NULL || *name == 0)
    {
        return 0;
    }

    const char *base = strrchr(name, '/');
    base = base ? base + 1 : name;

    return strcmp(base, (const char *)data) == 0;
}

static bool has_library(const char *soname)
{
    return dl_iterate_phdr(library_callback, (void *)soname) != 0;
}

static bool is_self(const char *path)
{
    return strcmp(path, self_exe) == 0;
}

static bool is_root_only(const char *path)
{
    struct stat st;
    if(stat(path, &st) != 0)
    {
        return false;
    }

    return S_ISREG(st.st_mode) && st.st_uid == 0 && (st.st_mode & (S_IWGRP | S_IWOTH)) == 0;
}

static bool array_matches(plist_t filter,
                          const char *key,
                          bool (*check)(const char *))
{
    plist_t array = plist_dict_get_item(filter, key);
    if(array == NULL || plist_get_node_type(array) != PLIST_ARRAY)
    {
        return false;
    }

    uint32_t count = plist_array_get_size(array);
    for(uint32_t i = 0; i < count; i++)
    {
        plist_t item = plist_array_get_item(array, i);
        if(item == NULL || plist_get_node_type(item) != PLIST_STRING)
        {
            continue;
        }

        const char *value = plist_get_string_ptr(item, NULL);
        if(value && check(value))
        {
            return true;
        }
    }
    return false;
}

static bool is_global(plist_t filter)
{
    plist_t node = plist_dict_get_item(filter, "Global");
    if(node == NULL || plist_get_node_type(node) != PLIST_BOOLEAN)
    {
        return false;
    }

    uint8_t value = 0;
    plist_get_bool_val(node, &value);
    return value != 0;
}

static bool filter_matches(const char *path)
{
    plist_t root = NULL;
    if(plist_read_from_file(path, &root, NULL) != PLIST_ERR_SUCCESS || root == NULL)
    {
        return false;
    }

    bool match = false;
    if(plist_get_node_type(root) == PLIST_DICT)
    {
        plist_t filter = plist_dict_get_item(root, "Filter");
        if(filter && plist_get_node_type(filter) == PLIST_DICT)
        {
            match = is_global(filter) || array_matches(filter, "Executables", is_self) || array_matches(filter, "Libraries", has_library);
        }
    }

    plist_free(root);
    return match;
}

static int is_plist(const struct dirent *entry)
{
    size_t length = strlen(entry->d_name);
    return length > 6 && strcmp(entry->d_name + length - 6, ".plist") == 0;
}

__attribute__((constructor))
static void tweakinject_init(void)
{
    /* safe mode */
    if(access(TWEAK_DISABLE, F_OK) == 0)
    {
        return;
    }

    /* need the path */
    ssize_t n = readlink("/proc/self/exe", self_exe, sizeof(self_exe) - 1);
    if(n < 0)
    {
        return;
    }
    self_exe[n] = 0;

    struct dirent **list;
    int count = scandir(TWEAK_DIR, &list, is_plist, alphasort);
    if(count < 0)
    {
        return;
    }

    for(int i = 0; i < count; i++)
    {
        char path[PATH_MAX];
        snprintf(path, sizeof(path), TWEAK_DIR "/%s", list[i]->d_name);

        /* the filter has to be root's, and the tweak it names too */
        if(is_root_only(path) && filter_matches(path))
        {
            strcpy(path + strlen(path) - 6, ".so");
            if(!is_root_only(path))
            {
                fprintf(stderr, "tweakinject: %s is not owned by root or writable by others\n", path);
            }
            else if(dlopen(path, RTLD_NOW) == NULL)
            {
                fprintf(stderr, "tweakinject: %s\n", dlerror());
            }
        }

        free(list[i]);
    }
    free(list);
}
