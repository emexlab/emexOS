/* SPDX-License-Identifier: GPL-2.0 */

#include <linux/fb.h>
#include <linux/init.h>
#include <linux/io.h>
#include <linux/memblock.h>
#include <linux/string.h>
#include <linux/console.h>
#include <linux/device.h>
#include <asm/bootinfo.h>
#include <asm/emex64.h>
#include <asm/setup.h>

static bool bootlogo_held = false;
static bool bootlogo_requested = false;

static int __init bootlogo_param(char *arg)
{
    bootlogo_requested = true;
    return 0;
}

early_param("bootlogo", bootlogo_param);

#define GPU_SCAN_CTRL		0x200
#define GPU_SCAN_BASE		0x208
#define GPU_SCAN_WIDTH		0x210
#define GPU_SCAN_HEIGHT		0x218
#define GPU_SCAN_STRIDE		0x220
#define GPU_SCAN_FORMAT		0x228
#define GPU_SCAN_STATUS		0x230
#define GPU_FORMAT_I8		1
#define GPU_FORMAT_XRGB8888	2
#define GPU_MAX_DIM			4096
#define GPU_PALETTE			0x1000
#define GPU_REGS_SIZE		(GPU_PALETTE + 256 * 8)

static phys_addr_t fb_phys;
static unsigned long fb_size;
static unsigned long fb_lines;
static u32 *fb_pixels;
static unsigned long fb_gpu;
static u32 emex64fb_palette[16];
static u32 nibble[16][4] __aligned(8);
static u32 nibble_fg, nibble_bg;
static bool nibble_valid;

void __init emex64_fb_setup(void)
{
	struct emex64_board *b = &emex64_board;

	if(!b->fb_base || !b->gpu_regs || !b->fb_width || !b->fb_height)
	{
		return;
	}

	/* twice the screen to pan over */
	fb_lines = b->fb_height * 2;
	fb_size = PAGE_ALIGN(b->fb_width * fb_lines * 4);
	fb_phys = memblock_phys_alloc(fb_size, PAGE_SIZE);
	if(!fb_phys)
	{
		fb_lines = b->fb_height;
		fb_size = PAGE_ALIGN(b->fb_width * fb_lines * 4);
		fb_phys = memblock_phys_alloc(fb_size, PAGE_SIZE);
	}

	if(!fb_phys)
	{
		pr_warn("emex64-fb: no memory for a %lux%lu framebuffer\n", b->fb_width, b->fb_height);
		emex64_display = false;
	}
}

/* true color! */
static u32 emex64fb_color(struct fb_info *info, u32 color)
{
	if(info->fix.visual == FB_VISUAL_TRUECOLOR && color < 16)
	{
		return ((u32 *)info->pseudo_palette)[color];
	}
	return color;
}

static int emex64fb_setcolreg(unsigned int regno, unsigned int red, unsigned int green, unsigned int blue, unsigned int transp, struct fb_info *info)
{
	if(info->var.bits_per_pixel == 8)
	{
		if(regno >= 256)
		{
			return -EINVAL;
		}
		emex64_write(fb_gpu + GPU_PALETTE + regno * 8, (red >> 8) << 16 | (green >> 8) << 8 | (blue >> 8));
		return 0;
	}
	if(regno >= 16)
	{
		return -EINVAL;
	}
	((u32 *)info->pseudo_palette)[regno] = (red >> 8) << 16 | (green >> 8) << 8 | (blue >> 8);
	return 0;
}

static void emex64fb_fillrect(struct fb_info *info, const struct fb_fillrect *rect)
{
	u32 xres = info->var.xres, yres = info->var.yres_virtual;
	u32 pitch = info->fix.line_length / 4;
	u32 w, h, x, y, color;
	u32 *row;

	if(rect->rop != ROP_COPY)
	{
		cfb_fillrect(info, rect);
		return;
	}

	if(rect->dx >= xres || rect->dy >= yres)
	{
		return;
	}

	w = min(rect->width, xres - rect->dx);
	h = min(rect->height, yres - rect->dy);
	if(!w || !h)
	{
		return;
	}

	color = emex64fb_color(info, rect->color);
	row = fb_pixels + rect->dy * pitch + rect->dx;

	if((color & 0xff) * 0x01010101u == color)
	{
		if(w == pitch)
		{
			memset(row, color & 0xff, (size_t)h * pitch * 4);
			return;
		}
		for(y = 0; y < h; y++)
		{
			memset(row + y * pitch, color & 0xff, w * 4);
		}
		return;
	}

	for(x = 0; x < w; x++)
	{
		row[x] = color;
	}
	for(y = 1; y < h; y++)
	{
		memcpy(row + y * pitch, row, w * 4);
	}
}

static void emex64fb_copyarea(struct fb_info *info, const struct fb_copyarea *area)
{
	u32 xres = info->var.xres, yres = info->var.yres_virtual;
	u32 pitch = info->fix.line_length / 4;
	u32 w, h, y;
	u32 *src, *dst;

	if(area->sx >= xres || area->dx >= xres || area->sy >= yres || area->dy >= yres)
	{
		return;
	}
	w = min3(area->width, xres - area->sx, xres - area->dx);
	h = min3(area->height, yres - area->sy, yres - area->dy);
	if(!w || !h)
	{
		return;
	}

	src = fb_pixels + area->sy * pitch + area->sx;
	dst = fb_pixels + area->dy * pitch + area->dx;

	/* scroll very fast by movm */
	if(w == pitch)
	{
		memmove(dst, src, (size_t)h * pitch * 4);
		return;
	}

	/* down the screen, hush hush =3 */
	if(area->dy > area->sy)
	{
		for(y = h; y-- > 0;)
		{
			memmove(dst + y * pitch, src + y * pitch, w * 4);
		}
	}
	else
	{
		for(y = 0; y < h; y++)
		{
			memmove(dst + y * pitch, src + y * pitch, w * 4);
		}
	}
}

static void emex64fb_imageblit(struct fb_info *info, const struct fb_image *image)
{
	u32 pitch = info->fix.line_length / 4;
	u32 spitch = (image->width + 7) / 8;
	u32 fg, bg, x, y, n, i;

	/* a glyph */
	if(image->depth != 1 ||
	   image->dx + image->width > info->var.xres ||
	   image->dy + image->height > info->var.yres_virtual)
	{
		cfb_imageblit(info, image);
		return;
	}

	fg = emex64fb_color(info, image->fg_color);
	bg = emex64fb_color(info, image->bg_color);
	if(!nibble_valid || fg != nibble_fg || bg != nibble_bg)
	{
		for(n = 0; n < 16; n++)
		{
			for(i = 0; i < 4; i++)
			{
				nibble[n][i] = (n & (8 >> i)) ? fg : bg;
			}
		}
		nibble_fg = fg;
		nibble_bg = bg;
		nibble_valid = true;
	}

	for(y = 0; y < image->height; y++)
	{
		const u8 *s = (const u8 *)image->data + y * spitch;
		u32 *d = fb_pixels + (image->dy + y) * pitch + image->dx;

		/* 8 pixels per byte */
		for(x = 0; x + 8 <= image->width; x += 8, s++)
		{
			const u64 *hi = (const u64 *)nibble[*s >> 4];
			const u64 *lo = (const u64 *)nibble[*s & 15];
			u64 *q = (u64 *)(d + x);

			q[0] = hi[0];
			q[1] = hi[1];
			q[2] = lo[0];
			q[3] = lo[1];
		}
		for(; x < image->width; x++)
		{
			d[x] = (*s >> (7 - (x & 7))) & 1 ? fg : bg;
		}
	}
}

static int emex64fb_pan_display(struct fb_var_screeninfo *var, struct fb_info *info)
{
	if(var->xoffset || var->yoffset + info->var.yres > info->var.yres_virtual)
	{
		return -EINVAL;
	}
	if(bootlogo_held)
	{
    	return 0;
	}
	emex64_write(fb_gpu + GPU_SCAN_BASE, fb_phys + (phys_addr_t)var->yoffset * info->fix.line_length);
	return 0;
}

static int emex64fb_check_var(struct fb_var_screeninfo *var, struct fb_info *info)
{
	struct emex64_board *b = &emex64_board;
	bool indexed = var->bits_per_pixel == 8;

	if(indexed)
	{
		if(!var->xres || !var->yres || var->xres > GPU_MAX_DIM || var->yres > GPU_MAX_DIM ||
		   (unsigned long)var->xres * var->yres > fb_size)
		{
			return -EINVAL;
		}
		var->yres_virtual = var->yres;
		var->yoffset = 0;
	}
	else
	{
		var->xres = b->fb_width;
		var->yres = b->fb_height;
		var->yres_virtual = fb_lines;
		var->bits_per_pixel = 32;
		if(var->yoffset + var->yres > var->yres_virtual)
		{
			var->yoffset = 0;
		}
	}

	var->xres_virtual = var->xres;
	var->xoffset = 0;
	var->red.offset = indexed ? 0 : 16;
	var->green.offset = indexed ? 0 : 8;
	var->blue.offset = 0;
	var->red.length = var->green.length = var->blue.length = 8;
	var->red.msb_right = var->green.msb_right = var->blue.msb_right = 0;
	var->transp.offset = var->transp.length = var->transp.msb_right = 0;
	var->grayscale = 0;
	var->nonstd = 0;
	var->vmode = FB_VMODE_NONINTERLACED;
	return 0;
}

static int emex64fb_set_par(struct fb_info *info)
{
	unsigned long gpu = fb_gpu;
	bool indexed = info->var.bits_per_pixel == 8;

	info->fix.visual = indexed ? FB_VISUAL_PSEUDOCOLOR : FB_VISUAL_TRUECOLOR;
	info->fix.line_length = indexed ? info->var.xres : info->var.xres * 4;

	if(bootlogo_held)
	{
    	return 0;
	}

	emex64_write(gpu + GPU_SCAN_CTRL, 0);
	emex64_write(gpu + GPU_SCAN_BASE, fb_phys + (phys_addr_t)info->var.yoffset * info->fix.line_length);
	emex64_write(gpu + GPU_SCAN_WIDTH, info->var.xres);
	emex64_write(gpu + GPU_SCAN_HEIGHT, info->var.yres);
	emex64_write(gpu + GPU_SCAN_STRIDE, info->fix.line_length);
	emex64_write(gpu + GPU_SCAN_FORMAT, indexed ? GPU_FORMAT_I8 : GPU_FORMAT_XRGB8888);
	emex64_write(gpu + GPU_SCAN_CTRL, 1);
	return emex64_read(gpu + GPU_SCAN_STATUS) == 1 ? 0 : -EIO;
}

static const struct fb_ops emex64fb_ops = {
	.owner 			= THIS_MODULE,
	__FB_DEFAULT_IOMEM_OPS_RDWR,
	.fb_check_var	= emex64fb_check_var,
	.fb_set_par		= emex64fb_set_par,
	.fb_setcolreg	= emex64fb_setcolreg,
	.fb_fillrect	= emex64fb_fillrect,
	.fb_copyarea	= emex64fb_copyarea,
	.fb_imageblit	= emex64fb_imageblit,
	.fb_pan_display	= emex64fb_pan_display,
	__FB_DEFAULT_IOMEM_OPS_MMAP,
};

static ssize_t release_logo_store(struct device *dev, struct device_attribute *attr, const char *buf, size_t count);
static DEVICE_ATTR_WO(release_logo);

static int __init emex64_fb_init(void)
{
	struct emex64_board *b = &emex64_board;
	unsigned long gpu;
	struct fb_info *info;
	int ret;

	if(!fb_phys)
	{
		return -ENODEV;
	}
	gpu = (unsigned long)ioremap(b->gpu_regs, GPU_REGS_SIZE);
	if(!gpu)
	{
		pr_err("emex64-fb: the GPU's registers could not be mapped\n");
		return -ENOMEM;
	}
	fb_gpu = gpu;

	fb_pixels = __va(fb_phys);
	memset(fb_pixels, 0, fb_size);

	bootlogo_held = bootlogo_requested && !b->efi_system_table &&
    emex64_boot_info[BI_MAGIC] == E64BOOT_INFO_MAGIC &&
    emex64_boot_info[BI_VERSION] >= 3 &&
    emex64_boot_info[BI_FB_FORMAT] == GPU_FORMAT_I8;

	if(!bootlogo_held)
	{
    	emex64_write(gpu + GPU_SCAN_CTRL, 0);
    	emex64_write(gpu + GPU_SCAN_BASE, fb_phys);
    	emex64_write(gpu + GPU_SCAN_WIDTH, b->fb_width);
    	emex64_write(gpu + GPU_SCAN_HEIGHT, b->fb_height);
    	emex64_write(gpu + GPU_SCAN_STRIDE, b->fb_width * 4);
    	emex64_write(gpu + GPU_SCAN_FORMAT, GPU_FORMAT_XRGB8888);
    	emex64_write(gpu + GPU_SCAN_CTRL, 1);

    	if(emex64_read(gpu + GPU_SCAN_STATUS) != 1)
    	{
        	pr_err("emex64-fb: the scanout refused %lux%lu XRGB8888\n", b->fb_width, b->fb_height);
        	return -EIO;
    	}
	}

	info = framebuffer_alloc(0, NULL);
	if(!info)
	{
		return -ENOMEM;
	}

	info->fbops = &emex64fb_ops;
	/* reads are RAM and copies one instruction; with room, it pans */
	info->flags = FBINFO_HWACCEL_COPYAREA | FBINFO_HWACCEL_FILLRECT | FBINFO_READS_FAST;
	if(fb_lines > b->fb_height)
	{
		info->flags |= FBINFO_HWACCEL_YPAN;
		info->fix.ypanstep = 1;
	}
	info->pseudo_palette = emex64fb_palette;
	info->screen_base = (char __iomem *)fb_pixels;
	info->screen_size = fb_size;

	strscpy(info->fix.id, "emex64fb", sizeof(info->fix.id));
	info->fix.type = FB_TYPE_PACKED_PIXELS;
	info->fix.visual = FB_VISUAL_TRUECOLOR;
	info->fix.accel = FB_ACCEL_NONE;
	info->fix.smem_start = fb_phys;
	info->fix.smem_len = fb_size;
	info->fix.line_length = b->fb_width * 4;

	info->var.xres = info->var.xres_virtual = b->fb_width;
	info->var.yres = b->fb_height;
	info->var.yres_virtual = fb_lines;
	info->var.bits_per_pixel = 32;
	info->var.red.offset = 16;
	info->var.red.length = 8;
	info->var.green.offset = 8;
	info->var.green.length = 8;
	info->var.blue.offset = 0;
	info->var.blue.length = 8;
	info->var.activate = FB_ACTIVATE_NOW;
	info->var.vmode = FB_VMODE_NONINTERLACED;
	info->var.height = -1;
	info->var.width = -1;

	ret = register_framebuffer(info);
	if(ret)
	{
		framebuffer_release(info);
		return ret;
	}

	ret = device_create_file(info->dev, &dev_attr_release_logo);
	if(ret)
	{
    	bootlogo_held = false;
    	emex64fb_set_par(info);
    	pr_warn("emex64-fb: could not create logo release interface\n");
	}

	pr_info("emex64-fb: %lux%lu XRGB8888 at %pa%s\n", b->fb_width, b->fb_height, &fb_phys, fb_lines > b->fb_height ? ", panning" : "");
	return 0;
}

static ssize_t release_logo_store(struct device *dev,
                                 struct device_attribute *attr,
                                 const char *buf, size_t count)
{
    struct fb_info *info = dev_get_drvdata(dev);
    int ret = 0;

    if(!sysfs_streq(buf, "1"))
	{
        return -EINVAL;
	}

    console_lock();

    if(bootlogo_held)
    {
        bootlogo_held = false;
        ret = emex64fb_set_par(info);
    }

    console_unlock();

    return ret ? ret : count;
}

device_initcall(emex64_fb_init);
