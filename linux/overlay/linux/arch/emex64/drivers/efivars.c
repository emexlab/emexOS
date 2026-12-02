/* SPDX-License-Identifier: GPL-2.0 */

#include <linux/efi.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/printk.h>
#include <linux/slab.h>
#include <linux/string.h>
#include <linux/ucs2_string.h>
#include <linux/unaligned.h>
#include <asm/emex64.h>

#define STORE_SIGNATURE		0	/* 16 bytes */
#define STORE_SIZE			16
#define STORE_FORMAT		20
#define STORE_STATE			21
#define STORE_HEADER_SIZE	28
#define STORE_FORMATTED		0x5a
#define STORE_HEALTHY		0xfe

#define VAR_START_ID		0	/* VAR_DATA */
#define VAR_STATE			2
#define VAR_ATTRIBUTES		4
#define VAR_DATA			0x55aa
#define VAR_ALIGN			4

#define VAR_ADDED			0x3f
#define VAR_IN_DELETED		(VAR_ADDED & 0xfe)
#define VAR_DELETED			(VAR_ADDED & 0xfd)

#define VAR_MAX_SIZE		0x2000

#define VAR_SETTABLE		(EFI_VARIABLE_NON_VOLATILE | EFI_VARIABLE_BOOTSERVICE_ACCESS | EFI_VARIABLE_RUNTIME_ACCESS)

static const efi_guid_t store_plain = EFI_GUID(0xddcf3616, 0x3275, 0x4164, 0x98, 0xb6, 0xfe, 0x85, 0x70, 0x7f, 0xfe, 0x7d);
static const efi_guid_t store_authenticated = EFI_GUID(0xaaf32c78, 0x947b, 0x439a, 0xa1, 0x80, 0x2e, 0x14, 0x4e, 0xc3, 0x77, 0x92);

static u8 *store;
static u8 *scratch;
static u8 *record;
static u64 *saved;
static u32 store_size;
static u32 var_header_size;
static u32 var_sizes;

static struct efivars emex64_efivars;

static u32 name_bytes(const efi_char16_t *name)
{
	return (ucs2_strnlen(name, EFI_VAR_NAME_LEN / sizeof(efi_char16_t)) + 1) * sizeof(efi_char16_t);
}

static void store_save(void)
{
	u32 i;

	for(i = 0; i < store_size / 8; i++)
	{
		u64 v = get_unaligned_le64(store + i * 8);

		if(v != saved[i])
		{
			emex64_write(EMEX64_NVRAM + i * 8, v);
			saved[i] = v;
		}
	}
}

static u32 var_first(void)
{
	return ALIGN(STORE_HEADER_SIZE, VAR_ALIGN);
}

static bool var_valid(u32 off)
{
	return off + var_header_size <= store_size && get_unaligned_le16(store + off + VAR_START_ID) == VAR_DATA;
}

static u8 var_state(u32 off)
{
	return store[off + VAR_STATE];
}

static u32 var_attributes(u32 off)
{
	return get_unaligned_le32(store + off + VAR_ATTRIBUTES);
}

static u32 var_name_size(u32 off)
{
	u32 n = get_unaligned_le32(store + off + var_sizes);

	return n == U32_MAX ? 0 : n;
}

static u32 var_data_size(u32 off)
{
	u32 n = get_unaligned_le32(store + off + var_sizes + 4);

	return n == U32_MAX ? 0 : n;
}

static const efi_guid_t *var_vendor(u32 off)
{
	return (const efi_guid_t *)(store + off + var_sizes + 8);
}

static const u8 *var_name(u32 off)
{
	return store + off + var_header_size;
}

static const u8 *var_data(u32 off)
{
	return var_name(off) + var_name_size(off);
}

static u32 var_next(u32 off)
{
	u64 next = ALIGN((u64)off + var_header_size + var_name_size(off) + var_data_size(off), VAR_ALIGN);

	return next > store_size ? store_size : (u32)next;
}

static u32 store_end(void)
{
	u32 off;

	for(off = var_first(); var_valid(off); off = var_next(off));
	return off;
}

static bool var_is(u32 off, const efi_char16_t *name, u32 name_size, const efi_guid_t *vendor)
{
	return var_name_size(off) == name_size && !efi_guidcmp(*var_vendor(off), *vendor) && !memcmp(var_name(off), name, name_size);
}

static u32 var_find_state(const efi_char16_t *name, u32 name_size, const efi_guid_t *vendor, u8 state)
{
	u32 off;

	for(off = var_first(); var_valid(off); off = var_next(off))
	{
		if(var_state(off) == state && var_is(off, name, name_size, vendor))
		{
			return off;
		}
	}
	return 0;
}

static u32 var_find(const efi_char16_t *name, u32 name_size, const efi_guid_t *vendor)
{
	u32 off = var_find_state(name, name_size, vendor, VAR_ADDED);

	return off ? off : var_find_state(name, name_size, vendor, VAR_IN_DELETED);
}

static void var_delete(const efi_char16_t *name, u32 name_size, const efi_guid_t *vendor, u32 keep)
{
	u32 off;

	for(off = var_first(); var_valid(off); off = var_next(off))
	{
		if(off != keep && (var_state(off) == VAR_ADDED || var_state(off) == VAR_IN_DELETED) && var_is(off, name, name_size, vendor))
		{
			store[off + VAR_STATE] &= VAR_DELETED;
		}
	}
}

static bool var_alive(u32 off)
{
	if(var_state(off) == VAR_ADDED)
	{
		return true;
	}
	return var_state(off) == VAR_IN_DELETED && !var_find_state((const efi_char16_t *)var_name(off), var_name_size(off), var_vendor(off), VAR_ADDED);
}

static bool store_reclaim(u32 skip, u32 record_size)
{
	u32 off, to = var_first();

	memset(scratch, 0xff, store_size);
	memcpy(scratch, store, STORE_HEADER_SIZE);
	for(off = var_first(); var_valid(off); off = var_next(off))
	{
		u32 size = var_next(off) - off;

		if(off == skip || !var_alive(off))
		{
			continue;
		}
		memcpy(scratch + to, store + off, size);
		scratch[to + VAR_STATE] = VAR_ADDED;
		to += size;
	}
	if(record_size)
	{
		if(to + ALIGN(record_size, VAR_ALIGN) > store_size)
		{
			return false;
		}
		memcpy(scratch + to, record, record_size);
	}
	memcpy(store, scratch, store_size);
	store_save();
	return true;
}

static efi_status_t emex64_get_variable(efi_char16_t *name, efi_guid_t *vendor, u32 *attr, unsigned long *data_size, void *data)
{
	u32 off, size;

	if(!name || !vendor || !data_size)
	{
		return EFI_INVALID_PARAMETER;
	}
	if(!name[0])
	{
		return EFI_NOT_FOUND;
	}

	off = var_find(name, name_bytes(name), vendor);
	if(!off || !(var_attributes(off) & EFI_VARIABLE_RUNTIME_ACCESS))
	{
		return EFI_NOT_FOUND;
	}

	size = var_data_size(off);
	if(attr)
	{
		*attr = var_attributes(off);
	}
	if(*data_size < size)
	{
		*data_size = size;
		return EFI_BUFFER_TOO_SMALL;
	}
	if(!data)
	{
		return EFI_INVALID_PARAMETER;
	}
	memcpy(data, var_data(off), size);
	*data_size = size;
	return EFI_SUCCESS;
}

static efi_status_t emex64_get_next_variable(unsigned long *name_size, efi_char16_t *name, efi_guid_t *vendor)
{
	u32 off;

	if(!name_size || !name || !vendor)
	{
		return EFI_INVALID_PARAMETER;
	}

	if(!name[0])
	{
		off = var_first();
	}
	else
	{
		off = var_find(name, name_bytes(name), vendor);
		if(!off)
		{
			return EFI_INVALID_PARAMETER;
		}
		off = var_next(off);
	}

	for(; var_valid(off); off = var_next(off))
	{
		u32 size = var_name_size(off);

		if(!size || !var_alive(off) || !(var_attributes(off) & EFI_VARIABLE_RUNTIME_ACCESS))
		{
			continue;
		}
		if(*name_size < size)
		{
			*name_size = size;
			return EFI_BUFFER_TOO_SMALL;
		}
		memcpy(name, var_name(off), size);
		*vendor = *var_vendor(off);
		*name_size = size;
		return EFI_SUCCESS;
	}
	return EFI_NOT_FOUND;
}

static efi_status_t emex64_set_variable(efi_char16_t *name, efi_guid_t *vendor, u32 attr, unsigned long data_size, void *data)
{
	bool append = attr & EFI_VARIABLE_APPEND_WRITE;
	u32 name_size, old, old_size = 0, size, end;

	if(!name || !name[0] || !vendor || (data_size && !data))
	{
		return EFI_INVALID_PARAMETER;
	}
	attr &= ~EFI_VARIABLE_APPEND_WRITE;
	if(attr & ~VAR_SETTABLE)
	{
		return EFI_UNSUPPORTED;
	}

	name_size = name_bytes(name);
	old = var_find(name, name_size, vendor);
	if(old && !(var_attributes(old) & EFI_VARIABLE_RUNTIME_ACCESS))
	{
		return EFI_WRITE_PROTECTED;
	}

	if((!data_size && !append) || !(attr & (EFI_VARIABLE_BOOTSERVICE_ACCESS | EFI_VARIABLE_RUNTIME_ACCESS)))
	{
		if(!old)
		{
			return EFI_NOT_FOUND;
		}
		var_delete(name, name_size, vendor, 0);
		store_save();
		return EFI_SUCCESS;
	}

	if(attr != VAR_SETTABLE || (old && var_attributes(old) != attr))
	{
		return EFI_INVALID_PARAMETER;
	}
	if(append && old)
	{
		if(!data_size)
		{
			return EFI_SUCCESS;
		}
		old_size = var_data_size(old);
	}
	if(data_size > VAR_MAX_SIZE || var_header_size + name_size + old_size + data_size > VAR_MAX_SIZE)
	{
		return EFI_INVALID_PARAMETER;
	}

	size = var_header_size + name_size + old_size + data_size;
	memset(record, 0, var_header_size);
	put_unaligned_le16(VAR_DATA, record + VAR_START_ID);
	record[VAR_STATE] = VAR_ADDED;
	put_unaligned_le32(attr, record + VAR_ATTRIBUTES);
	put_unaligned_le32(name_size, record + var_sizes);
	put_unaligned_le32(old_size + data_size, record + var_sizes + 4);
	memcpy(record + var_sizes + 8, vendor, sizeof(*vendor));
	memcpy(record + var_header_size, name, name_size);
	if(old_size)
	{
		memcpy(record + var_header_size + name_size, var_data(old), old_size);
	}
	memcpy(record + var_header_size + name_size + old_size, data, data_size);

	end = store_end();
	if(end + ALIGN(size, VAR_ALIGN) > store_size)
	{
		return store_reclaim(old, size) ? EFI_SUCCESS : EFI_OUT_OF_RESOURCES;
	}

	if(old)
	{
		store[old + VAR_STATE] &= VAR_IN_DELETED;
		store_save();
	}
	memcpy(store + end, record, size);
	store_save();
	if(old)
	{
		var_delete(name, name_size, vendor, end);
		store_save();
	}
	return EFI_SUCCESS;
}

static efi_status_t emex64_query_variable_info(u32 attr, u64 *storage_space, u64 *remaining_space, u64 *max_variable_size)
{
	u32 off, used = var_first();

	if(!storage_space || !remaining_space || !max_variable_size)
	{
		return EFI_INVALID_PARAMETER;
	}
	if((attr & VAR_SETTABLE) != VAR_SETTABLE)
	{
		return EFI_UNSUPPORTED;
	}

	for(off = var_first(); var_valid(off); off = var_next(off))
	{
		if(var_alive(off))
		{
			used += var_next(off) - off;
		}
	}
	*storage_space = store_size - var_first();
	*remaining_space = store_size - used;
	*max_variable_size = VAR_MAX_SIZE - var_header_size;
	return EFI_SUCCESS;
}

static const struct efivar_operations emex64_efivar_ops = {
	.get_variable			= emex64_get_variable,
	.get_next_variable		= emex64_get_next_variable,
	.set_variable			= emex64_set_variable,
	.query_variable_info	= emex64_query_variable_info,
};

static int __init emex64_efivars_init(void)
{
	u8 header[32];
	efi_guid_t signature;
	u32 i;

	if(!efi_enabled(EFI_BOOT))
	{
		return 0;
	}

	for(i = 0; i < sizeof(header); i += 8)
	{
		put_unaligned_le64(emex64_read(EMEX64_NVRAM + i), header + i);
	}
	memcpy(&signature, header + STORE_SIGNATURE, sizeof(signature));
	store_size = get_unaligned_le32(header + STORE_SIZE);
	if(!efi_guidcmp(signature, store_authenticated))
	{
		var_header_size = 60;
		var_sizes = 36;
	}
	else if(!efi_guidcmp(signature, store_plain))
	{
		var_header_size = 32;
		var_sizes = 8;
	}
	else
	{
		pr_info("emex64: no UEFI variable store in the NVRAM\n");
		return 0;
	}
	if(header[STORE_FORMAT] != STORE_FORMATTED || header[STORE_STATE] != STORE_HEALTHY ||
	   store_size < 1024 || store_size > EMEX64_NVRAM_BYTES || (store_size & 7))
	{
		pr_warn("emex64: the UEFI variable store in the NVRAM is damaged, left alone\n");
		return 0;
	}

	store = kmalloc(store_size, GFP_KERNEL);
	scratch = kmalloc(store_size, GFP_KERNEL);
	record = kmalloc(VAR_MAX_SIZE, GFP_KERNEL);
	saved = kmalloc_array(store_size / 8, sizeof(u64), GFP_KERNEL);
	if(!store || !scratch || !record || !saved)
	{
		kfree(store);
		kfree(scratch);
		kfree(record);
		kfree(saved);
		return -ENOMEM;
	}
	for(i = 0; i < store_size / 8; i++)
	{
		saved[i] = emex64_read(EMEX64_NVRAM + i * 8);
		put_unaligned_le64(saved[i], store + i * 8);
	}

	pr_info("emex64: UEFI variables from the NVRAM, %u KiB\n", store_size >> 10);
	return efivars_register(&emex64_efivars, &emex64_efivar_ops);
}

device_initcall(emex64_efivars_init);
