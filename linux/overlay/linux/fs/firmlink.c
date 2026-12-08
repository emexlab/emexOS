/* SPDX-License-Identifier: GPL-2.0 */

#include <linux/firmlink.h>
#include <linux/fs.h>
#include <linux/namei.h>
#include <linux/mount.h>
#include <linux/fs_struct.h>
#include <linux/init_task.h>
#include <linux/sched/task.h>
#include <linux/string.h>
#include <linux/printk.h>
#include <linux/nsproxy.h>
#include <linux/capability.h>
#include <linux/kobject.h>
#include <linux/sysfs.h>
#include <linux/slab.h>
#include <linux/mutex.h>
#include <linux/init.h>
#include "mount.h"

/* TODO: remove the limitation and make it dynamic */
#define FIRMLINK_MAX 32

static struct {
	struct path source;
	struct path target;
} links[FIRMLINK_MAX];

static struct path system_root;
static unsigned int nr_links;
static DEFINE_MUTEX(register_lock);
extern struct kobject *fs_kobj;

bool firmlink_find(const struct path *path, bool reverse, struct path *out)
{
	unsigned int i, n = smp_load_acquire(&nr_links);
	for(i = 0; i < n; i++)
	{
		const struct path *key = reverse ? &links[i].target : &links[i].source;
		if(path_equal(path, key))
		{
			if(out)
			{
				*out = reverse ? links[i].source : links[i].target;
			}
			return true;
		}
	}
	return false;
}

bool firmlink_match(const struct path *path, bool reverse)
{
	return firmlink_find(path, reverse, NULL);
}

bool firmlink_root_ok(const struct path *root)
{
	return smp_load_acquire(&nr_links) && root->mnt && path_equal(root, &system_root) && current->nsproxy && current->nsproxy->mnt_ns == init_task.nsproxy->mnt_ns;
}

static ssize_t register_store(struct kobject *kobj, struct kobj_attribute *attr, const char *buf, size_t count)
{
	struct path root = {}, data = {}, src = {}, dst = {};
	char *copy, *cursor, *line, *target, *full;
	unsigned int n = 0, i;
	int err = -EINVAL;

	if(!capable(CAP_SYS_ADMIN) || !current->nsproxy || current->nsproxy->mnt_ns != init_task.nsproxy->mnt_ns)
	{
		return -EPERM;
	}
	copy = kstrndup(buf, count, GFP_KERNEL);
	if(!copy)
	{
		return -ENOMEM;
	}
	mutex_lock(&register_lock);
	if(nr_links)
	{
		err = -EBUSY;
		goto out;
	}
	cursor = copy;
	line = strsep(&cursor, "\n");
	if(!line || *line != '/')
	{
		goto out;
	}
	get_fs_root(current->fs, &root);
	if(!sb_rdonly(root.mnt->mnt_sb) || root.dentry != root.mnt->mnt_root)
	{
		goto out;
	}
	err = kern_path(line, LOOKUP_DIRECTORY | LOOKUP_NO_SYMLINKS, &data);
	if(err)
	{
		goto out;
	}
	err = -EINVAL;
	if(data.mnt == root.mnt || data.dentry != data.mnt->mnt_root || !path_is_under(&data, &root))
	{
		goto out;
	}
	while((target = strsep(&cursor, "\n")) != NULL)
	{
		char *entry = strim(target);
		if(!*entry || *entry == '#')
		{
			continue;
		}
		target = strpbrk(entry, " \t");
		if(!target || *entry != '/' || n == FIRMLINK_MAX)
		{
			goto invalid;
		}
		*target++ = '\0';
		target = skip_spaces(target);
		if(!*target || *target == '/' || strpbrk(target, " \t"))
		{
			goto invalid;
		}
		full = kasprintf(GFP_KERNEL, "%s/%s", line, target);
		if(!full)
		{
			err = -ENOMEM;
			goto out;
		}
		err = kern_path(entry, LOOKUP_DIRECTORY | LOOKUP_NO_SYMLINKS, &src);
		if(!err)
		{
			err = kern_path(full, LOOKUP_DIRECTORY | LOOKUP_NO_SYMLINKS, &dst);
		}
		kfree(full);
		if(err)
		{
			goto out;
		}
		if(src.mnt != root.mnt || dst.mnt != data.mnt || path_equal(&src, &root) || path_equal(&dst, &data) || !path_is_under(&src, &root) || !path_is_under(&dst, &data) || path_is_under(&data, &src))
		{
			goto invalid;
		}
		for(i = 0; i < n; i++)
		{
			if(path_is_under(&src, &links[i].source) || path_is_under(&links[i].source, &src) || path_is_under(&dst, &links[i].target) || path_is_under(&links[i].target, &dst))
			{
				goto invalid;
			}
		}
		links[n].source = src;
		links[n++].target = dst;
		src = (struct path){};
		dst = (struct path){};
	}
	if(!n)
	{
		goto invalid;
	}
	system_root = root;
	root = (struct path){};
	smp_store_release(&nr_links, n);
	pr_info("firmlinks: registered %u directory associations\n", n);
	err = count;
	goto out;
invalid:
	err = -EINVAL;
out:
	if(err < 0)
	{
		while(n)
		{
			--n;
			path_put(&links[n].source);
			path_put(&links[n].target);
		}
	}
	if(src.mnt)
	{
		path_put(&src);
	}
	if(dst.mnt)
	{
		path_put(&dst);
	}
	if(data.mnt)
	{
		path_put(&data);
	}
	if(root.mnt)
	{
		path_put(&root);
	}
	mutex_unlock(&register_lock);
	kfree(copy);
	return err;
}

static struct kobj_attribute register_attr = __ATTR(register, 0200, NULL, register_store);
static int __init firmlink_init(void)
{
	struct kobject *kobj = kobject_create_and_add("firmlinks", fs_kobj);
	int err;
	if(!kobj)
	{
		return -ENOMEM;
	}
	err = sysfs_create_file(kobj, &register_attr.attr);
	if(err)
	{
		kobject_put(kobj);
	}
	return err;
}
late_initcall(firmlink_init);
