/* SPDX-License-Identifier: GPL-2.0 */

#include <linux/elf.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/linkage.h>
#include <linux/notifier.h>
#include <linux/panic_notifier.h>
#include <linux/printk.h>
#include <linux/sizes.h>
#include <linux/string.h>
#include <linux/unaligned.h>
#include <asm/bootinfo.h>
#include <asm/emex64.h>
#include <asm/page.h>
#include <asm/sections.h>
#include <asm/setup.h>

#define KASLR_ALIGN	SZ_64K

extern char _start[];
extern const Elf64_Rela __rela_dyn_start[], __rela_dyn_end[];
extern const u64 __relr_dyn_start[], __relr_dyn_end[];

unsigned long emex64_kaslr_offset __ro_after_init;
unsigned long emex64_reloc_entry __initdata;
unsigned long emex64_reloc_info __initdata;

struct kaslr_pick {
	unsigned long size;
	unsigned long low, high;
	unsigned long keep, keep_end;
	unsigned long slots;
	unsigned long want;
	unsigned long found;
};

static void __init kaslr_span(struct kaslr_pick *p, unsigned long start, unsigned long end)
{
	unsigned long n;

	start = ALIGN(start, KASLR_ALIGN);
	if(end < start || end - start < p->size)
	{
		return;
	}
	n = (end - start - p->size) / KASLR_ALIGN + 1;
	if(!p->found && p->want >= p->slots && p->want - p->slots < n)
	{
		p->found = start + (p->want - p->slots) * KASLR_ALIGN;
	}
	p->slots += n;
}

static void __init kaslr_range(struct kaslr_pick *p, unsigned long start, unsigned long end)
{
	start = max(start, p->low);
	end = min(end, p->high);
	if(start >= end)
	{
		return;
	}
	if(p->keep_end > start && p->keep < end)
	{
		if(p->keep > start)
		{
			kaslr_span(p, start, p->keep);
		}
		if(p->keep_end < end)
		{
			kaslr_span(p, p->keep_end, end);
		}
		return;
	}
	kaslr_span(p, start, end);
}

static bool __init kaslr_walk(struct kaslr_pick *p, const unsigned long *bi)
{
	unsigned long end = bi[BI_MEMORY_SIZE], off;

	p->slots = 0;
	p->found = 0;
	if(bi[BI_VERSION] >= 5 && bi[BI_EFI_MMAP])
	{
		unsigned long map = bi[BI_EFI_MMAP], size = bi[BI_EFI_MMAP_SIZE], stride = bi[BI_EFI_MMAP_DESC_SIZE];

		if(stride < sizeof(struct emex64_efi_desc) || size > EARLY_MAP || map > EARLY_MAP - size)
		{
			return false;
		}
		p->keep = map;
		p->keep_end = map + size;
		for(off = 0; off + sizeof(struct emex64_efi_desc) <= size; off += stride)
		{
			const struct emex64_efi_desc *d = __va(map + off);

			if(d->type == EMEX64_EFI_CONVENTIONAL && d->pages < (1UL << 40))
			{
				kaslr_range(p, d->phys, d->phys + (d->pages << 12));
			}
		}
		return true;
	}

	if(bi[BI_VERSION] >= 3 && bi[BI_FB_BASE] && bi[BI_FB_BASE] < end)
	{
		end = bi[BI_FB_BASE];
	}
	kaslr_range(p, bi[BI_FIRMWARE_END], end);
	return true;
}

static unsigned long __init kaslr_random(void)
{
	unsigned long random, time;
	__asm__ __volatile__("rdrnd %0" : "=r"(random) : : "memory");
	__asm__ __volatile__("rdtime %0" : "=r"(time) : : "memory");
	return random ^ (time * 0x9E3779B97F4A7C15UL);
}

static bool __init kaslr_disabled(const unsigned long *bi)
{
	if(strstr(CONFIG_CMDLINE, "nokaslr"))
	{
		return true;
	}
	return bi[BI_VERSION] >= 5 && strnstr((const char *)&bi[BI_CMDLINE], "nokaslr", BI_CMDLINE_SIZE - 1);
}

static u8 *__init kaslr_place(u8 *image, unsigned long size, unsigned long at)
{
	unsigned long text = (unsigned long)_text;
	if(at < text || at - text > size - 8)
	{
		return NULL;
	}
	return image + (at - text);
}

static void __init kaslr_apply(u8 *image, unsigned long size, unsigned long offset)
{
	const Elf64_Rela *rela;
	const u64 *relr;
	unsigned long at = 0;
	u8 *place;

	for(rela = __rela_dyn_start; rela < __rela_dyn_end; rela++)
	{
		if(ELF64_R_TYPE(rela->r_info) != R_EMEX64_RELATIVE)
		{
			continue;
		}
		place = kaslr_place(image, size, rela->r_offset);
		if(place)
		{
			put_unaligned_le64(rela->r_addend + offset, place);
		}
	}

	for(relr = __relr_dyn_start; relr < __relr_dyn_end; relr++)
	{
		u64 entry = *relr;

		if(!(entry & 1))
		{
			at = entry;
			place = kaslr_place(image, size, at);
			if(place)
			{
				put_unaligned_le64(get_unaligned_le64(place) + offset, place);
			}
			at += 8;
			continue;
		}
		for(unsigned long bits = entry >> 1, word = at; bits; bits >>= 1, word += 8)
		{
			if(!(bits & 1))
			{
				continue;
			}
			place = kaslr_place(image, size, word);
			if(place)
			{
				put_unaligned_le64(get_unaligned_le64(place) + offset, place);
			}
		}
		at += 63 * 8;
	}
}

asmlinkage void __init relocate_kernel(const unsigned long *bi)
{
	unsigned long text = __pa_symbol(_text), size = _end - _text;
	unsigned long data = __bss_start - _text, offset;
	struct kaslr_pick pick = { .size = size };
	u8 *image;

	if(bi[BI_MAGIC] != E64BOOT_INFO_MAGIC || kaslr_disabled(bi))
	{
		return;
	}
	if((unsigned long)__rela_dyn_end == (unsigned long)__rela_dyn_start && (unsigned long)__relr_dyn_end == (unsigned long)__relr_dyn_start)
	{
		return;
	}
	if(emex64_read(EMEX64_MC + MC_KTRR_LOCKED))
	{
		return;
	}

	pick.low = text + size;
	pick.high = min(bi[BI_MEMORY_SIZE], EARLY_MAP);
	pick.want = ULONG_MAX;
	if(!kaslr_walk(&pick, bi) || !pick.slots)
	{
		return;
	}
	pick.want = kaslr_random() % pick.slots;
	kaslr_walk(&pick, bi);
	if(!pick.found)
	{
		return;
	}

	offset = pick.found - text;
	image = __va(pick.found);
	memcpy(image, _text, data);
	memset(image + data, 0, size - data);
	kaslr_apply(image, size, offset);
	*(unsigned long *)((u8 *)&emex64_kaslr_offset + offset) = offset;

	if(emex64_read(EMEX64_MC + MC_KTRR_SIZE) && emex64_read(EMEX64_MC + MC_KTRR_BASE) == text)
	{
		emex64_write(EMEX64_MC + MC_KTRR_BASE, text + offset);
	}

	emex64_reloc_info = __pa_symbol(emex64_boot_info);
	emex64_reloc_entry = __pa_symbol(_start) + offset;
}

static int __init nokaslr_param(char *s)
{
	return 0;
}
early_param("nokaslr", nokaslr_param);

static int kaslr_panic(struct notifier_block *nb, unsigned long action, void *data)
{
	if(emex64_kaslr_offset)
	{
		pr_emerg("Kernel Offset: 0x%lx\n", emex64_kaslr_offset);
	}
	else
	{
		pr_emerg("Kernel Offset: disabled\n");
	}
	return NOTIFY_DONE;
}

static struct notifier_block kaslr_panic_block = {
	.notifier_call = kaslr_panic,
};

static int __init kaslr_panic_init(void)
{
	atomic_notifier_chain_register(&panic_notifier_list, &kaslr_panic_block);
	return 0;
}

core_initcall(kaslr_panic_init);
