/* SPDX-License-Identifier: GPL-2.0 */

#include <linux/init.h>
#include <linux/fs.h>
#include <linux/miscdevice.h>
#include <linux/module.h>
#include <linux/string.h>
#include <linux/uaccess.h>
#include <linux/io.h>
#include <linux/capability.h>
#include <linux/mutex.h>
#include <uapi/linux/emex64_img4.h>
#include <asm/ebootinfo.h>
#include <asm/emex64.h>

#define NVRAM_PHYS                   (EMEX64_MMIO_PHYS + 11 * EMEX64_MMIO_PAGE)

#define NVRAM_REG_NONCE_CTRL         0x10008
#define NVRAM_REG_AP_NONCE           0x10010
#define NVRAM_REG_BOOT_NONCE         0x10030
#define NVRAM_REG_AP_NONCE_GENERATOR 0x10050

#define NVRAM_NONCE_GENERATE         1
#define NVRAM_NONCE_COMMIT           2
#define NVRAM_NONCE_BYTES            32

static u8 boot_digest[EMEX64_IM4M_DIGEST_SIZE] __ro_after_init;
static u8 install_digest[EMEX64_IM4M_DIGEST_SIZE] __ro_after_init;
static u64 ecid __ro_after_init;
static struct emex64_img4_device img4_device __ro_after_init;
static bool install_environment __ro_after_init;
static DEFINE_MUTEX(nonce_commit_lock);
static bool nonce_committed;

static int emex64_get_apnonce(struct emex64_apnonce *nonce,
                              bool generate)
{
    void __iomem *regs;
    u64 value;
    int i, j;
    int ret = 0;

    regs = ioremap(NVRAM_PHYS + NVRAM_REG_NONCE_CTRL, 8 + NVRAM_NONCE_BYTES);
    if(!regs)
    {
        return -ENOMEM;
    }

    mutex_lock(&nonce_commit_lock);
    if(generate)
    {
        writeq(NVRAM_NONCE_GENERATE, regs);
        if(readq(regs))
        {
            ret = -EIO;
            goto out;
        }
    }

    for(i = 0; i < NVRAM_NONCE_BYTES; i += 8)
    {
        value = readq(regs + 8 + i);
        for(j = 0; j < 8; j++)
        {
            nonce->bytes[i + j] = (u8)(value >> (8 * j));
        }
    }

out:
    mutex_unlock(&nonce_commit_lock);
    iounmap(regs);
    return ret;
}

static ssize_t apnonce_read(struct file *file,
                            char __user *buf,
                            size_t count,
                            loff_t *pos)
{
    struct emex64_apnonce nonce;
    int ret;

    ret = emex64_get_apnonce(&nonce, false);
    if(ret)
    {
        return ret;
    }

    return simple_read_from_buffer(buf, count, pos,
                                   nonce.bytes,
                                   sizeof(nonce.bytes));
}

static long apnonce_ioctl(struct file *file,
                          unsigned int cmd,
                          unsigned long arg)
{
    struct emex64_apnonce nonce;
    int ret;

    if(cmd != EMEX64_APNONCE_GENERATE)
    {
        return -ENOTTY;
    }

    if(!capable(CAP_SYS_ADMIN))
    {
        return -EPERM;
    }

    if(install_environment)
    {
        return -EPERM;
    }

    ret = emex64_get_apnonce(&nonce, true);
    if(ret)
    {
        return ret;
    }

    return copy_to_user((void __user *)arg, &nonce, sizeof(nonce)) ? -EFAULT : 0;
}

static ssize_t apngen_read(struct file *file,
                           char __user *buf,
                           size_t count,
                           loff_t *pos)
{
    void __iomem *reg;
    __le64 generator;

    reg = ioremap(NVRAM_PHYS + NVRAM_REG_AP_NONCE_GENERATOR, 8);
    if(!reg)
    {
        return -ENOMEM;
    }

    generator = cpu_to_le64(readq(reg));
    iounmap(reg);

    return simple_read_from_buffer(buf, count, pos, &generator, sizeof(generator));
}

static int emex64_commit_boot_nonce(void)
{
    void __iomem *ctrl;
    u64 status;

    ctrl = ioremap(NVRAM_PHYS + NVRAM_REG_NONCE_CTRL, 8);
    if(!ctrl)
    {
        return -ENOMEM;
    }

    writeq(NVRAM_NONCE_COMMIT, ctrl);
    status = readq(ctrl);

    iounmap(ctrl);
    return status ? -EIO : 0;
}

static ssize_t boot_read(struct file *file, char __user *buf, size_t count, loff_t *pos)
{
	return simple_read_from_buffer(buf, count, pos, boot_digest, sizeof(boot_digest));
}

static ssize_t install_read(struct file *file, char __user *buf, size_t count, loff_t *pos)
{
	return simple_read_from_buffer(buf, count, pos, install_digest, sizeof(install_digest));
}

static ssize_t ecid_read(struct file *file, char __user *buf, size_t count, loff_t *pos)
{
	return simple_read_from_buffer(buf, count, pos, &ecid, sizeof(ecid));
}

static long img4_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
	if(cmd != EMEX64_IM4M_GET_DEVICE)
	{
		return -ENOTTY;
	}
	return copy_to_user((void __user *)arg, &img4_device, sizeof(img4_device)) ? -EFAULT : 0;
}

static long install_ioctl(struct file *file,
                          unsigned int cmd,
                          unsigned long arg)
{
    if(cmd != EMEX64_IM4M_COMMIT_NONCE)
    {
        return img4_ioctl(file, cmd, arg);
    }

    if(!capable(CAP_SYS_ADMIN))
    {
        return -EPERM;
    }

    mutex_lock(&nonce_commit_lock);

	int ret;
    if(nonce_committed)
    {
        ret = -EALREADY;
        goto out;
    }

    ret = emex64_commit_boot_nonce();
    if(!ret)
    {
        nonce_committed = true;
        pr_info("emex64-img4: BootNonce committed\n");
    }

out:
    mutex_unlock(&nonce_commit_lock);
    return ret;
}

static const struct file_operations boot_fops = {
	.owner = THIS_MODULE,
	.read = boot_read,
	.unlocked_ioctl = img4_ioctl,
};

static const struct file_operations install_fops = {
	.owner = THIS_MODULE,
	.read = install_read,
	.unlocked_ioctl = install_ioctl,
};

static const struct file_operations ecid_fops = {
	.owner = THIS_MODULE,
	.read = ecid_read,
	.unlocked_ioctl = img4_ioctl,
};

/*
 * new silly /dev devices >~<
 *
 * but they are now 0400, since
 * normal users shouldn't be able to
 * read these kind of informations.
 */
static struct miscdevice boot_misc = {
	.minor = MISC_DYNAMIC_MINOR,
	.name = "im4m",
	.fops = &boot_fops,
	.mode = 0400,
};

static struct miscdevice install_misc = {
	.minor = MISC_DYNAMIC_MINOR,
	.name = "install-im4m",
	.fops = &install_fops,
	.mode = 0400,
};

static struct miscdevice ecid_misc = {
	.minor = MISC_DYNAMIC_MINOR,
	.name = "ecid",
	.fops = &ecid_fops,
	.mode = 0400,
};

static const struct file_operations apnonce_fops = {
    .owner = THIS_MODULE,
    .read = apnonce_read,
    .unlocked_ioctl = apnonce_ioctl,
};

static const struct file_operations apngen_fops = {
    .owner = THIS_MODULE,
    .read = apngen_read,
};

static struct miscdevice apnonce_misc = {
    .minor = MISC_DYNAMIC_MINOR,
    .name = "apnonce",
    .fops = &apnonce_fops,
    .mode = 0400,
};

static struct miscdevice apngen_misc = {
    .minor = MISC_DYNAMIC_MINOR,
    .name = "apngen",
    .fops = &apngen_fops,
    .mode = 0400,
};

static int __init emex64_img4_init(void)
{
	const struct eboot_info *ei = &emex64_eboot_info;
	u64 flags;
	int ret;

	if(ei->magic != EBOOT_INFO_MAGIC || ei->version < 2)
	{
		return 0;
	}

	flags = ei->im4m_flags;
	install_environment = !!(flags & EBOOT_IM4M_INSTALL);

	if(!(flags & EBOOT_IM4M_CURRENT))
	{
		return 0;
	}

	memcpy(boot_digest, ei->im4m_digest, sizeof(boot_digest));

	if(!memchr_inv(boot_digest, 0, sizeof(boot_digest)))
	{
		return -EINVAL;
	}

	img4_device.ecid = ei->img4_ecid;
	img4_device.epoch = ei->img4_epoch;
	img4_device.chip = ei->img4_chip;
	img4_device.board = ei->img4_board;

	memcpy(img4_device.nonce_hash, ei->img4_nonce_hash, sizeof(img4_device.nonce_hash));

	if(!img4_device.ecid)
	{
		return -EINVAL;
	}

	if(flags & EBOOT_IM4M_INSTALL)
	{
		memcpy(install_digest, ei->install_im4m_digest, sizeof(install_digest));
		if(!memchr_inv(install_digest, 0, sizeof(install_digest)))
		{
			return -EINVAL;
		}
	}

	ret = misc_register(&boot_misc);
	if(ret)
	{
		return ret;
	}

	if(flags & EBOOT_IM4M_INSTALL)
	{
		ret = misc_register(&install_misc);
		if(ret)
		{
			misc_deregister(&boot_misc);
			return ret;
		}
	}

	ecid = img4_device.ecid;

	ret = misc_register(&ecid_misc);
	if(ret)
	{
		misc_deregister(&boot_misc);
		misc_deregister(&install_misc);
		return ret;
	}

	pr_info("emex64-img4: authenticated boot manifest handoff available\n");

	ret = misc_register(&apnonce_misc);
	if(ret)
	{
		misc_deregister(&boot_misc);
		misc_deregister(&install_misc);
		misc_deregister(&ecid_misc);
    	return ret;
	}

	ret = misc_register(&apngen_misc);
	if(ret)
	{
		misc_deregister(&boot_misc);
		misc_deregister(&install_misc);
		misc_deregister(&ecid_misc);
		misc_deregister(&apnonce_misc);
    	return ret;
	}

	return 0;
}

late_initcall(emex64_img4_init);
