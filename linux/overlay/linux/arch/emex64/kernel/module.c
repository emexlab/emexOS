/* SPDX-License-Identifier: GPL-2.0 */

#include <linux/elf.h>
#include <linux/execmem.h>
#include <linux/kernel.h>
#include <linux/moduleloader.h>
#include <linux/pgtable.h>
#include <linux/sort.h>
#include <linux/string.h>
#include <linux/unaligned.h>
#include <asm/setup.h>

struct plt_entry {
	u8 ldq[4];
	u64 disp;
	u8 b[4];
	u64 target;
} __packed;

static const u8 plt_ldq[4] = { 0x0A, 0x78, 0x1B, 0x70 };
static const u8 plt_b[4] = { 0x26, 0x78, 0x01, 0x01 };

static bool is_branch(unsigned int type)
{
	return type == R_EMEX64_BRANCH32 || type == R_EMEX64_BRANCH32_B4 || type == R_EMEX64_PLT32 || type == R_EMEX64_PLT32_B4;
}

static int cmp_u32(const void *a, const void *b)
{
	u32 x = *(const u32 *)a, y = *(const u32 *)b;
	return x < y ? -1 : x > y;
}

int module_frob_arch_sections(Elf_Ehdr *hdr, Elf_Shdr *sechdrs, char *secstrings, struct module *mod)
{
	unsigned int i, j, n = 0, max = 0;
	u32 *syms;

	if(emex64_ktrr)
	{
		pr_err("%s: modules need ktrr=off: with KTRR locked, kernel code runs from the kernel text only\n", mod->name);
		return -EPERM;
	}

	mod->arch.plt = NULL;
	for(i = 0; i < hdr->e_shnum; i++)
	{
		if(!strcmp(secstrings + sechdrs[i].sh_name, ".plt"))
		{
			mod->arch.plt = &sechdrs[i];
		}
		else if(sechdrs[i].sh_type == SHT_RELA)
		{
			max += sechdrs[i].sh_size / sizeof(Elf64_Rela);
		}
	}
	if(!mod->arch.plt)
	{
		pr_err("%s: no .plt section\n", mod->name);
		return -ENOEXEC;
	}

	syms = kvmalloc_array(max ?: 1, sizeof(*syms), GFP_KERNEL);
	if(!syms)
	{
		return -ENOMEM;
	}
	for(i = 0; i < hdr->e_shnum; i++)
	{
		Elf64_Rela *rela = (void *)hdr + sechdrs[i].sh_offset;
		Elf64_Sym *symtab;

		if(sechdrs[i].sh_type != SHT_RELA || !(sechdrs[sechdrs[i].sh_info].sh_flags & SHF_EXECINSTR))
		{
			continue;
		}
		symtab = (void *)hdr + sechdrs[sechdrs[i].sh_link].sh_offset;
		for(j = 0; j < sechdrs[i].sh_size / sizeof(*rela); j++)
		{
			u32 s = ELF64_R_SYM(rela[j].r_info);
			if(is_branch(ELF64_R_TYPE(rela[j].r_info)) && symtab[s].st_shndx == SHN_UNDEF)
			{
				syms[n++] = s;
			}
		}
	}
	sort(syms, n, sizeof(*syms), cmp_u32, NULL);
	for(i = 0, j = 0; i < n; i++)
	{
		if(i == 0 || syms[i] != syms[i - 1])
		{
			j++;
		}
	}
	kvfree(syms);

	mod->arch.plt->sh_type = SHT_NOBITS;
	mod->arch.plt->sh_flags = SHF_EXECINSTR | SHF_ALLOC;
	mod->arch.plt->sh_addralign = 8;
	mod->arch.plt->sh_size = (j + 1) * sizeof(struct plt_entry);
	mod->arch.plt_count = 0;
	mod->arch.plt_max = j + 1;
	return 0;
}

static struct plt_entry *plt_get(struct module *mod, u64 target)
{
	struct plt_entry *plt = (struct plt_entry *)mod->arch.plt->sh_addr;
	unsigned int i;

	for(i = 0; i < mod->arch.plt_count; i++)
	{
		if(plt[i].target == target)
		{
			return &plt[i];
		}
	}
	if(mod->arch.plt_count == mod->arch.plt_max)
	{
		return NULL;
	}
	plt = &plt[mod->arch.plt_count++];
	memcpy(plt->ldq, plt_ldq, sizeof(plt_ldq));
	plt->disp = offsetof(struct plt_entry, target);
	memcpy(plt->b, plt_b, sizeof(plt_b));
	plt->target = target;
	return plt;
}

static void write_bits32(u8 *loc, u64 val, unsigned int shift)
{
	unsigned int n = (shift + 32 + 7) / 8, i;
	u64 cur = 0;

	for(i = 0; i < n; i++)
	{
		cur |= (u64)loc[i] << (8 * i);
	}
	cur &= ~(0xffffffffULL << shift);
	cur |= (val & 0xffffffffULL) << shift;
	for(i = 0; i < n; i++)
	{
		loc[i] = cur >> (8 * i);
	}
}

int apply_relocate_add(Elf_Shdr *sechdrs, const char *strtab, unsigned int symindex, unsigned int relsec, struct module *me)
{
	Elf64_Rela *rela = (void *)sechdrs[relsec].sh_addr;
	unsigned int i;

	for(i = 0; i < sechdrs[relsec].sh_size / sizeof(*rela); i++)
	{
		u8 *loc = (u8 *)sechdrs[sechdrs[relsec].sh_info].sh_addr + rela[i].r_offset;
		Elf64_Sym *sym = (Elf64_Sym *)sechdrs[symindex].sh_addr + ELF64_R_SYM(rela[i].r_info);
		unsigned int type = ELF64_R_TYPE(rela[i].r_info);
		u64 s = sym->st_value, p = (u64)loc;
		s64 a = rela[i].r_addend, v;

		switch(type)
		{
			case R_EMEX64_NONE:
				break;
			case R_EMEX64_ABS64:
				put_unaligned_le64(s + a, loc);
				break;
			case R_EMEX64_ABS32:
				put_unaligned_le32(s + a, loc);
				break;
			case R_EMEX64_ABS16:
				put_unaligned_le16(s + a, loc);
				break;
			case R_EMEX64_ABS8:
				*loc = s + a;
				break;
			case R_EMEX64_PC64:
				put_unaligned_le64(s + a - p, loc);
				break;
			case R_EMEX64_PC32:
				v = s + a - p;
				if(v != (s32)v)
				{
					goto range;
				}
				put_unaligned_le32(v, loc);
				break;
			case R_EMEX64_BRANCH32:
			case R_EMEX64_BRANCH32_B4:
			case R_EMEX64_PLT32:
			case R_EMEX64_PLT32_B4:
				v = s + a - p;
				if(v != (s32)v)
				{
					struct plt_entry *plt = plt_get(me, s);

					if(!plt)
					{
						pr_err("%s: out of PLT entries\n", me->name);
						return -ENOEXEC;
					}
					v = (u64)plt + a - p;
					if(v != (s32)v)
					{
						goto range;
					}
				}
				write_bits32(loc, v, type == R_EMEX64_BRANCH32_B4 || type == R_EMEX64_PLT32_B4 ? 4 : 0);
				break;
			default:
				pr_err("%s: relocation type %u is not supported\n", me->name, type);
				return -ENOEXEC;
		}

		continue;
range:
		pr_err("%s: relocation type %u at %px to %s is out of range\n", me->name, type, loc, strtab + sym->st_name);
		return -ENOEXEC;
	}

	return 0;
}

static struct execmem_info execmem_info __ro_after_init;

struct execmem_info __init *execmem_arch_setup(void)
{
	execmem_info = (struct execmem_info){
		.ranges = {
			[EXECMEM_DEFAULT] = {
				.start		= MODULES_VADDR,
				.end		= MODULES_END,
				.pgprot		= PAGE_KERNEL_EXEC,
				.alignment	= 1,
			},
		},
	};
	return &execmem_info;
}
