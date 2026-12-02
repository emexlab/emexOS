/*
 * SPDX-License-Identifier: AGPL-3.0-or-later
 *
 * Copyright (C) 2026 emexlab
 *
 * This file is part of sdrestart.
 *
 * sdrestart is free software: you can redistribute it and/or modify
 * it under the terms of the GNU Affero General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * sdrestart is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public License
 * along with sdrestart. If not, see <https://www.gnu.org/licenses/>.
 */

#include <stdio.h>
#include <unistd.h>
#include <systemd/sd-bus.h>

int main(int argc, char *argv[])
{
    /* first validate we are super user */
    if(geteuid() != 0 || getegid() != 0)
    {
        printf("error: has to be launched as super user\n");
        return 1;
    }

    /* need connection to systemd */
    sd_bus *bus = NULL;
    sd_bus_error error = SD_BUS_ERROR_NULL;

    int ret = sd_bus_open_system(&bus);
    if(ret < 0)
    {
        fprintf(stderr, "sdrestart: cannot establish connection to systemd's bus: %s\n", strerror(-ret));
        return 1;
    }

    /* bye bye, cya again */
    ret = sd_bus_call_method(bus, "org.freedesktop.systemd1", "/org/freedesktop/systemd1", "org.freedesktop.systemd1.Manager", "StartUnit", &error, NULL, "ss", "soft-reboot.target", "replace-irreversibly");
    if(ret < 0)
    {
        fprintf(stderr, "systemd said nuh uh: %s\n", error.message);
        sd_bus_error_free(&error);
        sd_bus_unref(bus);
        return 1;
    }

    sd_bus_unref(bus);
    return 0;
}
