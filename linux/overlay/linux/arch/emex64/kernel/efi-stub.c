/* SPDX-License-Identifier: GPL-2.0 */

#include <linux/stddef.h>
#include <linux/types.h>
#include <generated/utsrelease.h>
#include <asm/bootinfo.h>
#include <asm/csr.h>
#include <asm/emex64.h>
#include <asm/page.h>

extern char _text[], _start[], __bss_start[], _end[];

typedef unsigned long efi_status_t;

#define EFI_ERROR					(1UL << 63)
#define EFI_LOAD_ERROR				(EFI_ERROR | 1)
#define EFI_BUFFER_TOO_SMALL		(EFI_ERROR | 5)

#define EFI_PAGE_SIZE				4096UL
#define EFI_ALLOCATE_MAX_ADDRESS	1
#define EFI_LOADER_DATA				2
#define EFI_GOP_BGRX				1

#define STUB_LOW_MEMORY				(64UL << 20)
#define STUB_BOOT_INFO_VERSION		5
#define STUB_PCIE_ID				(EMEX64_PHYS(EMEX64_PCIE) + 0x00)
#define STUB_PCIE_ECAM				(EMEX64_PHYS(EMEX64_PCIE) + 0x08)
#define STUB_PCIE_MAGIC				0x49435045UL
#define STUB_LAPIC_VERSION			(EMEX64_PHYS(EMEX64_LAPIC) + 0x08)

struct efi_guid {
	u32 a;
	u16 b;
	u16 c;
	u8 d[8];
};

struct efi_table_header {
	u64 signature;
	u32 revision;
	u32 header_size;
	u32 crc32;
	u32 reserved;
};

struct efi_text_output {
	void *reset;
	efi_status_t (*output_string)(struct efi_text_output *self, const u16 *text);
};

struct efi_boot_services {
	struct efi_table_header header;
	void *raise_tpl;
	void *restore_tpl;
	efi_status_t (*allocate_pages)(unsigned long type, unsigned long memory_type, unsigned long pages, u64 *memory);
	void *free_pages;
	efi_status_t (*get_memory_map)(unsigned long *size, void *map, unsigned long *key, unsigned long *desc_size, u32 *desc_version);
	void *allocate_pool;
	void *free_pool;
	void *create_event;
	void *set_timer;
	void *wait_for_event;
	void *signal_event;
	void *close_event;
	void *check_event;
	void *install_protocol_interface;
	void *reinstall_protocol_interface;
	void *uninstall_protocol_interface;
	efi_status_t (*handle_protocol)(void *handle, const struct efi_guid *protocol, void **interface);
	void *reserved;
	void *register_protocol_notify;
	void *locate_handle;
	void *locate_device_path;
	void *install_configuration_table;
	void *load_image;
	void *start_image;
	void *exit;
	void *unload_image;
	efi_status_t (*exit_boot_services)(void *image, unsigned long key);
	void *get_next_monotonic_count;
	void *stall;
	void *set_watchdog_timer;
	void *connect_controller;
	void *disconnect_controller;
	void *open_protocol;
	void *close_protocol;
	void *open_protocol_information;
	void *protocols_per_handle;
	void *locate_handle_buffer;
	efi_status_t (*locate_protocol)(const struct efi_guid *protocol, void *registration, void **interface);
};

struct efi_system_table {
	struct efi_table_header header;
	u16 *firmware_vendor;
	u32 firmware_revision;
	void *console_in_handle;
	void *console_in;
	void *console_out_handle;
	struct efi_text_output *console_out;
	void *standard_error_handle;
	void *standard_error;
	void *runtime_services;
	struct efi_boot_services *boot_services;
	unsigned long table_entries;
	void *configuration_table;
};

struct efi_loaded_image {
	u32 revision;
	void *parent_handle;
	struct efi_system_table *system_table;
	void *device_handle;
	void *file_path;
	void *reserved;
	u32 load_options_size;
	void *load_options;
	void *image_base;
	u64 image_size;
};

struct efi_gop_info {
	u32 version;
	u32 width;
	u32 height;
	u32 pixel_format;
	u32 pixel_mask[4];
	u32 pixels_per_line;
};

struct efi_gop_mode {
	u32 max_mode;
	u32 mode;
	struct efi_gop_info *info;
	unsigned long info_size;
	u64 fb_base;
	unsigned long fb_size;
};

struct efi_gop {
	void *query_mode;
	void *set_mode;
	void *blt;
	struct efi_gop_mode *mode;
};

static const struct efi_guid loaded_image_guid = {
	0x5B1B31A1, 0x9562, 0x11D2, { 0x8E, 0x3F, 0x00, 0xA0, 0xC9, 0x69, 0x72, 0x3B }
};

static const struct efi_guid gop_guid = {
	0x9042A9DE, 0x23DC, 0x4A38, { 0x96, 0xFB, 0x7A, 0xDE, 0xD0, 0x80, 0x51, 0x6A }
};

static inline unsigned long mmio_read(unsigned long addr)
{
	return *(volatile unsigned long *)addr;
}

static inline void stub_copy(void *to, const void *from, unsigned long size)
{
	__asm__ __volatile__("cpym %0, %1, %2" : : "r"(to), "r"(from), "r"(size) : "memory");
}

static inline void stub_fill(void *to, unsigned long value, unsigned long size)
{
	__asm__ __volatile__("setm %0, %1, %2" : : "r"(to), "r"(value), "r"(size) : "memory");
}

static void stub_say(struct efi_system_table *table, const char *text)
{
	struct efi_text_output *out = table->console_out;
	u16 line[96];
	unsigned int n = 0;

	if(!out)
	{
		return;
	}

	while(*text)
	{
		if(*text == '\n')
		{
			line[n++] = '\r';
		}
		line[n++] = (u8)*text++;
		if(n >= 92)
		{
			line[n] = 0;
			out->output_string(out, line);
			n = 0;
		}
	}

	if(n)
	{
		line[n] = 0;
		out->output_string(out, line);
	}
}

static unsigned long stub_gpu_registers(void)
{
	unsigned long ecam, config, id;
	unsigned int device;

	if((mmio_read(STUB_PCIE_ID) & 0xffffffffUL) != STUB_PCIE_MAGIC)
	{
		return 0;
	}

	ecam = mmio_read(STUB_PCIE_ECAM);
	for(device = 0; device < 32; device++)
	{
		config = ecam + ((unsigned long)device << 16);
		id = mmio_read(config);
		if((id & 0xffff) == 0xe640 && ((id >> 16) & 0xffff) == 0x0003)
		{
			return mmio_read(config + 0x40);
		}
	}
	return 0;
}

static void stub_screen(struct efi_boot_services *services, unsigned long *info)
{
	struct efi_gop *gop = NULL;
	unsigned long registers;

	if(services->locate_protocol(&gop_guid, NULL, (void **)&gop) || !gop || !gop->mode || !gop->mode->info)
	{
		return;
	}
	if(gop->mode->info->pixel_format != EFI_GOP_BGRX)
	{
		return;
	}

	registers = stub_gpu_registers();
	if(!registers)
	{
		return;
	}

	info[BI_FB_BASE] = gop->mode->fb_base;
	info[BI_FB_WIDTH] = gop->mode->info->width;
	info[BI_FB_HEIGHT] = gop->mode->info->height;
	info[BI_FB_STRIDE] = (unsigned long)gop->mode->info->pixels_per_line * 4;
	info[BI_FB_FORMAT] = 2;
	info[BI_GPU_REGS] = registers;
}

static void stub_command_line(struct efi_boot_services *services, void *image, unsigned long *info)
{
	struct efi_loaded_image *loaded = NULL;
	char *line = (char *)&info[BI_CMDLINE];
	const u16 *options;
	unsigned long count, i, n = 0;

	if(services->handle_protocol(image, &loaded_image_guid, (void **)&loaded) || !loaded)
	{
		return;
	}

	options = loaded->load_options;
	count = loaded->load_options_size / 2;
	if(!options || !count)
	{
		return;
	}

	for(i = 0; i < count && options[i] == ' '; i++)
	{
	}
	for(; i < count && options[i] && n < BI_CMDLINE_SIZE - 1; i++)
	{
		line[n++] = options[i] < 0x80 ? (char)options[i] : '?';
	}
	line[n] = 0;
}

static void stub_boot_info(struct efi_system_table *table, void *image, unsigned long *info, unsigned long size)
{
	static const char name[] = "Linux " UTS_RELEASE;
	char *to = (char *)&info[BI_NAME];
	unsigned long cores, i;

	stub_fill(info, 0, 512);
	info[BI_MAGIC] = E64BOOT_INFO_MAGIC;
	info[BI_VERSION] = STUB_BOOT_INFO_VERSION;
	info[BI_MEMORY_SIZE] = mmio_read(EMEX64_PHYS(EMEX64_MC) + MC_SIZE);
	info[BI_FIRMWARE_END] = KERNEL_LOAD;
	info[BI_IMAGE_START] = KERNEL_LOAD;
	info[BI_IMAGE_END] = KERNEL_LOAD + size;

	for(i = 0; i < 31 && i < sizeof(name) - 1; i++)
	{
		to[i] = name[i];
	}

	cores = (mmio_read(STUB_LAPIC_VERSION) >> 8) & 0xff;
	info[BI_CORES] = cores ? cores : 1;

	stub_screen(table->boot_services, info);
	info[BI_EFI_SYSTEM_TABLE] = (unsigned long)table;
	stub_command_line(table->boot_services, image, info);
}

static bool stub_overlaps(unsigned long a, unsigned long a_size, unsigned long b, unsigned long b_size)
{
	return a < b + b_size && b < a + a_size;
}

static void stub_enter(unsigned long entry, unsigned long *info)
{
	unsigned long stat;

	__asm__ __volatile__("cmovb %0, 7" : "=r"(stat));
	if(stat & STAT_TRAPS)
	{
		register unsigned long r0 __asm__("r0") = (unsigned long)info;

		stat &= ~(STAT_IE | STAT_PIE | STAT_PEL);
		stat |= 1UL << STAT_PEL_SHIFT;
		__asm__ __volatile__("cmov 7, %1\n\t"
			"cmov 9, %2\n\t"
			"eret"
			: : "r"(r0), "r"(stat), "r"(entry) : "memory");
	}
	else
	{
		((void (*)(unsigned long *))entry)(info);
	}

	for(;;)
	{
	}
}

efi_status_t emex64_efi_entry(void *image, struct efi_system_table *table);

efi_status_t emex64_efi_entry(void *image, struct efi_system_table *table)
{
	struct efi_boot_services *services = table->boot_services;
	unsigned long loaded = (unsigned long)_text;
	unsigned long size = _end - _text;
	unsigned long file = __bss_start - _text;
	unsigned long entry = KERNEL_LOAD + (_start - _text);
	unsigned long map_size = 0, key = 0, desc_size = 0, pages, buffer, stat;
	unsigned long *info;
	u32 desc_version = 0;
	u64 area;
	void *map;
	efi_status_t status;
	int tries;

	stub_say(table, "EFI stub: Linux " UTS_RELEASE "\n");

	if(loaded != KERNEL_LOAD && stub_overlaps(loaded, size, KERNEL_LOAD, size))
	{
		stub_say(table, "EFI stub: the firmware loaded the image where the kernel goes\n");
		return EFI_LOAD_ERROR;
	}

	status = services->get_memory_map(&map_size, NULL, &key, &desc_size, &desc_version);
	if(status != EFI_BUFFER_TOO_SMALL)
	{
		stub_say(table, "EFI stub: the firmware does not say how long its memory map is\n");
		return EFI_LOAD_ERROR;
	}
	pages = (map_size + EFI_PAGE_SIZE - 1) / EFI_PAGE_SIZE + 2;
	area = STUB_LOW_MEMORY - 1;
	status = services->allocate_pages(EFI_ALLOCATE_MAX_ADDRESS, EFI_LOADER_DATA, pages, &area);
	if(status)
	{
		stub_say(table, "EFI stub: no memory below 64 MiB for the memory map\n");
		return status;
	}
	if(stub_overlaps(area, pages * EFI_PAGE_SIZE, KERNEL_LOAD, size))
	{
		stub_say(table, "EFI stub: the memory map would be where the kernel goes\n");
		return EFI_LOAD_ERROR;
	}

	info = (unsigned long *)area;
	map = (void *)(area + EFI_PAGE_SIZE);
	buffer = (pages - 1) * EFI_PAGE_SIZE;

	stub_boot_info(table, image, info, size);

	for(tries = 0; tries < 2; tries++)
	{
		map_size = buffer;
		status = services->get_memory_map(&map_size, map, &key, &desc_size, &desc_version);
		if(status)
		{
			return status;
		}
		status = services->exit_boot_services(image, key);
		if(!status)
		{
			break;
		}
	}
	if(status)
	{
		return status;
	}

	info[BI_EFI_MMAP] = (unsigned long)map;
	info[BI_EFI_MMAP_SIZE] = map_size;
	info[BI_EFI_MMAP_DESC_SIZE] = desc_size;
	info[BI_EFI_MMAP_DESC_VERSION] = desc_version;

	__asm__ __volatile__("cmovb %0, 7" : "=r"(stat));
	stat &= ~STAT_IE;
	__asm__ __volatile__("cmov 7, %0" : : "r"(stat) : "memory");

	if(loaded != KERNEL_LOAD)
	{
		stub_copy((void *)KERNEL_LOAD, (void *)loaded, file);
		stub_fill((void *)(KERNEL_LOAD + file), 0, size - file);
	}

	stub_enter(entry, info);
	return EFI_LOAD_ERROR;
}
