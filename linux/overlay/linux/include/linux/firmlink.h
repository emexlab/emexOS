/* SPDX-License-Identifier: GPL-2.0 */

#ifndef _LINUX_FIRMLINK_H
#define _LINUX_FIRMLINK_H

#include <linux/path.h>
#include <linux/types.h>

#ifdef CONFIG_FIRMLINKS
bool firmlink_match(const struct path *path, bool reverse);
bool firmlink_find(const struct path *path, bool reverse, struct path *out);
bool firmlink_root_ok(const struct path *root);
#else
static inline bool firmlink_match(const struct path *p, bool r)
{
	return false;
}

static inline bool firmlink_find(const struct path *p, bool r, struct path *o)
{
	return false;
}

static inline bool firmlink_root_ok(const struct path *p)
{
	return false;
}
#endif /* CONFIG_FIRMLINKS */

#endif /* _LINUX_FIRMLINK_H */
