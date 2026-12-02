/* SPDX-License-Identifier: GPL-2.0 */

#define LOAD_OFFSET	PAGE_OFFSET

#include <asm/vmlinux.lds.h>
#include <asm/page.h>
#include <asm/cache.h>
#include <asm/thread_info.h>

OUTPUT_ARCH(emex64)
ENTRY(_start_phys)

jiffies = jiffies_64;

SECTIONS
{
	. = PAGE_OFFSET + KERNEL_LOAD;
	_text = .;
	HEAD_TEXT_SECTION
	.text : AT(ADDR(.text) - LOAD_OFFSET) {
		_stext = .;
		TEXT_TEXT
		SCHED_TEXT
		LOCK_TEXT
		KPROBES_TEXT
		ENTRY_TEXT
		IRQENTRY_TEXT
		SOFTIRQENTRY_TEXT
		*(.fixup)
		/* the KTRR region ends here: on a page boundary */
		. = ALIGN(PAGE_SIZE);
		_etext = .;
	}

	RO_DATA(PAGE_SIZE)
	EXCEPTION_TABLE(16)

	. = ALIGN(PAGE_SIZE);
	__init_begin = .;
	INIT_TEXT_SECTION(PAGE_SIZE)
	INIT_DATA_SECTION(16)
	PERCPU_SECTION(L1_CACHE_BYTES)
#ifdef CONFIG_RELOCATABLE
	. = ALIGN(8);
	.rela.dyn : AT(ADDR(.rela.dyn) - LOAD_OFFSET) {
		__rela_dyn_start = .;
		*(.rela .rela*)
		__rela_dyn_end = .;
	}
	. = ALIGN(8);
	.relr.dyn : AT(ADDR(.relr.dyn) - LOAD_OFFSET) {
		__relr_dyn_start = .;
		*(.relr.dyn)
		__relr_dyn_end = .;
	}
#endif
	. = ALIGN(PAGE_SIZE);
	__init_end = .;

	_sdata = .;
	RW_DATA(L1_CACHE_BYTES, PAGE_SIZE, THREAD_SIZE)
	.got : AT(ADDR(.got) - LOAD_OFFSET) {
		*(.got) *(.got.plt)
	}
	.pecoff_edata_padding : AT(ADDR(.pecoff_edata_padding) - LOAD_OFFSET) {
		BYTE(0);
		. = ALIGN(512);
	}
	_edata = .;

	BSS_SECTION(0, PAGE_SIZE, 0)
	. = ALIGN(PAGE_SIZE);
	_end = .;

	_start_phys = _start - LOAD_OFFSET;

	__pecoff_text_size = ABSOLUTE(_etext - _text - EFI_HEADER_SIZE);
	__pecoff_data_rva = ABSOLUTE(_etext - _text);
	__pecoff_data_raw_size = ABSOLUTE(_edata - _etext);
	__pecoff_data_virt_size = ABSOLUTE(_end - _etext);
	__pecoff_image_size = ABSOLUTE(_end - _text);
	__pecoff_entry_rva = ABSOLUTE(emex64_efi_entry - _text);

	STABS_DEBUG
	DWARF_DEBUG
	ELF_DETAILS

	/DISCARD/ : {
		*(.interp .dynamic)
		*(.dynsym .dynstr .hash .gnu.hash)
	}
	DISCARDS
}
